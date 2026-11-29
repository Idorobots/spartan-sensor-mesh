package ssm.service

import cats.effect.*
import cats.implicits.*
import fs2.Stream
import fr.davit.scout.Zeroconf
import org.typelevel.log4cats.LoggerFactory
import org.typelevel.log4cats.slf4j.*
import ssm.Log.*

import scala.concurrent.duration.FiniteDuration

import java.net.{Inet4Address, InetAddress}
import java.util.Locale


trait MDNS {
  def responder(name: String, port: Int, dnsTTL: FiniteDuration, retryInterval: FiniteDuration): Resource[IO, Unit]
  def scanner(scanInterval: FiniteDuration): Resource[IO, Unit]

  def nodes: IO[Set[MDNS.Node]]
}

object MDNS {
  case class Node(hostname: String, port: Int, address: InetAddress)

  def apply(serviceName: String, serviceType: String): MDNS =
    new MDNSImpl(serviceName, serviceType)

  private[service] class MDNSImpl(serviceName: String, serviceType: String) extends MDNS {
    private val log = getLogger

    private val service = Zeroconf.Service(serviceName, serviceType)
    private val discoveredNodes = Ref.unsafe[IO, Set[Node]](Set.empty)

    // NOTE These are extracted for mocking in tests.
    protected[service] def scanStream: Stream[IO, Zeroconf.Instance] =
      MDNSDiscovery.scan(service)

    protected[service] def registerStream(name: String, port: Int, ttl: FiniteDuration): Stream[IO, Unit] =
      val instance = Zeroconf.Instance(service, name, port, name, Map.empty, Seq.empty)
      Zeroconf.register[IO](instance, ttl = ttl)

    private[service] def responderStream(name: String, port: Int, ttl: FiniteDuration, retryInterval: FiniteDuration): Stream[IO, Unit] =
      val instance = Zeroconf.Instance(service, name, port, name, Map.empty, Seq.empty)
      for
        _ <- log.info(s"Registering service $serviceName ($serviceType:$port) under the name '$name'.").stream
        att <- registerStream(name, port, ttl).attempts(Stream.constant(retryInterval))
        _ <- att.fold({ error =>
          log.error(s"mDNS responder failed: $error").stream
        }, _ => Stream.unit)
      yield ()

    private[service] def scannerStream(interval: FiniteDuration): Stream[IO, Set[Node]] =
      val single = for
        nodes <- scanStream
          .interruptAfter(interval)
          .evalMap { instance =>
            val address = instance.addresses.collectFirst { case ipv4: Inet4Address => ipv4 }
              .orElse(instance.addresses.find(a => !a.isLinkLocalAddress && !a.isAnyLocalAddress))
            address match
              case Some(value) => IO.pure(Some(Node(instance.target, instance.port, value)))
              case None => log.debug(s"Skipping unresolved mDNS instance '${instance.name}'.").as(None)
          }
          .unNone
          .compile
          .fold(Map.empty[(String, Int), Node]) { (nodes, node) =>
            nodes.updated((node.hostname.stripSuffix(".").toLowerCase(Locale.ROOT), node.port), node)
          }
        uniq = nodes.values.toSet
        _ <- log.debug(s"Updating mesh nodes: ${uniq}")
        _ <- discoveredNodes.set(uniq)
      yield uniq

      for
        _ <- log.info(s"Scanning for matching nodes every $interval.").stream
        scanner <- Stream.repeatEval(single.handleErrorWith { error =>
          log.error(error)("mDNS scan failed; keeping the last mesh and retrying.") *> discoveredNodes.get
        }).meteredStartImmediately(interval)
      yield scanner

    def responder(name: String, port: Int, ttl: FiniteDuration, retryInterval: FiniteDuration): Resource[IO, Unit] =
      responderStream(name, port, ttl, retryInterval).compile.drain.background.map(_ => ())

    def scanner(interval: FiniteDuration): Resource[IO, Unit] =
      scannerStream(interval).compile.drain.background.map(_ => ())

    def nodes: IO[Set[Node]] =
      discoveredNodes.get
  }
}
