package ssm.service

import cats.effect.*
import cats.implicits.*
import com.comcast.ip4s.*
import fr.davit.scout.Zeroconf
import fr.davit.taxonomy.fs2.Dns
import fr.davit.taxonomy.model.*
import fr.davit.taxonomy.model.record.*
import fr.davit.taxonomy.scodec.DnsCodec
import fs2.{Chunk, Stream}
import fs2.io.net.{DatagramSocket, Network, SocketOption}
import scodec.Codec
import ssm.Log.*

import java.net.{InetSocketAddress, NetworkInterface, StandardProtocolFamily}
import java.util.Locale
import scala.concurrent.duration.*
import scala.jdk.CollectionConverters.*

/** DNS-SD browsing that joins records across packets and across DNS sections.
  * Scout's scanner requires PTR/SRV/TXT/address records in one particular packet
  * layout, which is not shared by all ESP mDNS implementations.
  */
private[service] object MDNSDiscovery:
  private val log = getLogger
  private given Codec[DnsMessage] = DnsCodec.dnsMessage
  private val multicast = mipv4"224.0.0.251"
  private val port = Port.fromInt(5353).get
  private val destination = new InetSocketAddress("224.0.0.251", 5353)

  private def normalized(name: String): String =
    name.stripSuffix(".").toLowerCase(Locale.ROOT)

  private def serviceName(service: Zeroconf.Service): String =
    s"_${service.application}._${service.transport}.${service.domain}"

  private[service] def decode(bytes: Chunk[Byte]): Either[String, DnsMessage] =
    DnsCodec.dnsMessage.decode(bytes.toByteVector.toBitVector).toEither
      .leftMap(_.messageWithContext).map(_.value)

  private[service] case class CachedRecord(record: DnsResourceRecord, expires: FiniteDuration)

  private[service] case class Cache private (records: Vector[CachedRecord]):
    def observe(message: DnsMessage, now: FiniteDuration): Cache =
      val live = records.filter(_.expires > now)
      if message.header.`type` != DnsType.Response then copy(records = live)
      else
        val incoming = (message.answers ++ message.authorities ++ message.additionals)
          .filter(_.`class` == DnsRecordClass.Internet)
        val flushed = incoming.filter(r => r.cacheFlush && r.ttl > Duration.Zero)
        val kept = live.filterNot { cached =>
          incoming.exists(r => normalized(r.name) == normalized(cached.record.name) && r.data == cached.record.data) ||
            flushed.exists(r => normalized(r.name) == normalized(cached.record.name) && r.data.getClass == cached.record.data.getClass)
        }
        Cache(kept ++ incoming.filter(_.ttl > Duration.Zero).map(r => CachedRecord(r, now + r.ttl)))

    def instances(service: Zeroconf.Service, now: FiniteDuration): List[Zeroconf.Instance] =
      val live = records.filter(_.expires > now).map(_.record)
      val names = live.collect {
        case r @ DnsResourceRecord(_, _, _, _, DnsPTRRecordData(name))
            if normalized(r.name) == normalized(serviceName(service)) => name
      }.distinct
      names.toList.flatMap { name =>
        live.collectFirst {
          case r @ DnsResourceRecord(_, _, _, _, DnsSRVRecordData(_, _, port, target))
              if normalized(r.name) == normalized(name) =>
            val addresses = live.collect {
              case a @ DnsResourceRecord(_, _, _, _, DnsARecordData(address))
                  if normalized(a.name) == normalized(target) => address
              case a @ DnsResourceRecord(_, _, _, _, DnsAAAARecordData(address))
                  if normalized(a.name) == normalized(target) => address
            }.distinct
            Zeroconf.Instance(service, name, port, target, Map.empty, addresses)
        }
      }

    def questions(service: Zeroconf.Service, now: FiniteDuration): List[DnsQuestion] =
      val browse = DnsQuestion(serviceName(service), DnsRecordType.PTR, false, DnsRecordClass.Internet)
      val live = records.filter(_.expires > now).map(_.record)
      val resolve = live.toList.flatMap {
        case r @ DnsResourceRecord(_, _, _, _, DnsPTRRecordData(name))
            if normalized(r.name) == normalized(serviceName(service)) =>
          List(DnsQuestion(name, DnsRecordType.SRV, false, DnsRecordClass.Internet))
        case r @ DnsResourceRecord(_, _, _, _, DnsSRVRecordData(_, _, _, target))
            if normalized(r.name).endsWith("." + normalized(serviceName(service))) =>
          List(DnsQuestion(target, DnsRecordType.A, false, DnsRecordClass.Internet))
        case _ => Nil
      }
      (browse :: resolve).distinct

  private[service] object Cache:
    val empty: Cache = Cache(Vector.empty)

  // Socket setup follows Scout (Apache-2.0, Copyright 2020 Michel Davit).
  private def socket(interface: NetworkInterface): Resource[IO, DatagramSocket[IO]] =
    Network[IO].openDatagramSocket(
      port = Some(port),
      options = List(
        SocketOption.reuseAddress(true),
        SocketOption.broadcast(true),
        SocketOption.multicastInterface(interface),
        SocketOption.multicastTtl(255)
      ),
      protocolFamily = Some(StandardProtocolFamily.INET)
    ).evalTap(_.join(MulticastJoin.asm(multicast), interface).void)

  def scan(service: Zeroconf.Service): Stream[IO, Zeroconf.Instance] =
    val interfaces = IO.blocking {
      NetworkInterface.getNetworkInterfaces.asScala.toList.filter { interface =>
        interface.isUp && interface.supportsMulticast && !interface.isLoopback && !interface.isPointToPoint &&
          interface.getInterfaceAddresses.asScala.exists(_.getBroadcast != null)
      }
    }
    Stream.evalSeq(interfaces).map { interface =>
      val browse = for
        socket <- Stream.resource(socket(interface))
        cache <- Stream.eval(Ref.of[IO, Cache](Cache.empty))
        // Repeat active queries so split or lost SRV/A responses can be resolved.
        requests = (Stream.emit(()) ++ Stream.iterate(1.second)(t => (t * 3).min(1.minute)).flatMap(Stream.sleep_[IO]))
          .evalMap { _ => (cache.get, Clock[IO].monotonic).mapN(_.questions(service, _)) }
          .flatMap(questions => Stream.emit(DnsPacket(destination, DnsMessage.query(id = 0, isRecursionDesired = false, questions = questions))))
          .through(Dns.stream(socket))
        instance <- socket.reads.evalMap { packet =>
            IO(decode(packet.bytes)).flatMap {
              case Right(message) => IO.pure(Some(message))
              case Left(error) => log.debug(s"Ignoring malformed mDNS packet: $error").as(None)
            }
          }.unNone.concurrently(requests)
          .evalMap { message =>
            Clock[IO].monotonic.flatMap { now =>
              cache.modify { previous =>
                val current = previous.observe(message, now)
                (current, current.instances(service, now))
              }
            }
          }
          .changes(using cats.Eq.fromUniversalEquals)
          .flatMap(Stream.emits)
      yield instance

      browse.handleErrorWith { error =>
        Stream.eval(log.warn(error)(s"mDNS discovery failed on ${interface.getName}; retrying.")).drain ++ Stream.sleep_[IO](1.second)
      }.repeat
    }.parJoinUnbounded
