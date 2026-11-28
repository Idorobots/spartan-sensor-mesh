package ssm.service

import fr.davit.scout.Zeroconf
import fr.davit.taxonomy.model.*
import fr.davit.taxonomy.model.record.*
import fr.davit.taxonomy.scodec.DnsCodec
import fs2.Chunk
import munit.FunSuite

import java.net.{Inet4Address, InetAddress}
import scala.concurrent.duration.*

class MDNSDiscoverySuite extends FunSuite:
  private val service = Zeroconf.Service("ssm", "tcp")
  private val name = "device._ssm._tcp.local"
  private val target = "device.local"
  private val ip = InetAddress.getByName("192.168.1.50").asInstanceOf[Inet4Address]
  private val ptr = DnsResourceRecord("_ssm._tcp.local", false, DnsRecordClass.Internet, 120.seconds, DnsPTRRecordData(name))
  private val srv = DnsResourceRecord(name, true, DnsRecordClass.Internet, 120.seconds, DnsSRVRecordData(0, 0, 80, target))
  private val address = DnsResourceRecord(target, true, DnsRecordClass.Internet, 120.seconds, DnsARecordData(ip))
  private val txt = DnsResourceRecord(name, true, DnsRecordClass.Internet, 120.seconds, DnsTXTRecordData(Nil))

  private def response(answers: Seq[DnsResourceRecord], additionals: Seq[DnsResourceRecord] = Nil): DnsMessage =
    val header = DnsHeader(
      id = 0,
      `type` = DnsType.Response,
      opCode = DnsOpCode.StandardQuery,
      isAuthoritativeAnswer = true,
      isTruncated = false,
      isRecursionDesired = false,
      isRecursionAvailable = false,
      responseCode = DnsResponseCode.Success
    )
    DnsMessage(header, Nil, answers, Nil, additionals)

  private val expected = Zeroconf.Instance(service, name, 80, target, Map.empty, Seq(ip))

  test("Discovers ESP replies with every record in the answer section and no TXT") {
    val packet = DnsCodec.dnsMessage.encode(response(Seq(ptr, srv, address))).require.toByteVector
    val decoded = MDNSDiscovery.decode(Chunk.byteVector(packet)).toOption.get
    val cache = MDNSDiscovery.Cache.empty.observe(decoded, Duration.Zero)
    assertEquals(cache.instances(service, Duration.Zero), List(expected))
  }

  test("Still accepts Scout-style additional records with an empty TXT") {
    val cache = MDNSDiscovery.Cache.empty.observe(response(Seq(ptr), Seq(srv, txt, address)), Duration.Zero)
    assertEquals(cache.instances(service, Duration.Zero), List(expected))
  }

  test("Joins PTR, SRV and address records arriving in separate packets") {
    val pointer = MDNSDiscovery.Cache.empty.observe(response(Seq(ptr)), Duration.Zero)
    assert(pointer.questions(service, Duration.Zero).exists(q => q.name == name && q.`type` == DnsRecordType.SRV))
    val serviceRecord = pointer.observe(response(Seq(srv)), 1.second)
    assert(serviceRecord.instances(service, 1.second).head.addresses.isEmpty)
    assert(serviceRecord.questions(service, 1.second).exists(q => q.name == target && q.`type` == DnsRecordType.A))
    val resolved = serviceRecord.observe(response(Seq(address)), 2.seconds)
    assertEquals(resolved.instances(service, 2.seconds), List(expected))
  }

  test("Joins records arriving before their service pointer") {
    val cache = MDNSDiscovery.Cache.empty
      .observe(response(Seq(address)), Duration.Zero)
      .observe(response(Seq(srv)), 1.second)
      .observe(response(Seq(ptr)), 2.seconds)
    assertEquals(cache.instances(service, 2.seconds), List(expected))
  }

  test("Discovers multiple instances in one response") {
    val otherName = "other._ssm._tcp.local"
    val otherTarget = "other.local"
    val otherIp = InetAddress.getByName("192.168.1.51").asInstanceOf[Inet4Address]
    val cache = MDNSDiscovery.Cache.empty.observe(response(Seq(
      ptr, srv, address,
      ptr.copy(data = DnsPTRRecordData(otherName)),
      srv.copy(name = otherName, data = DnsSRVRecordData(0, 0, 8080, otherTarget)),
      address.copy(name = otherTarget, data = DnsARecordData(otherIp))
    )), Duration.Zero)
    assertEquals(cache.instances(service, Duration.Zero).toSet, Set(
      expected, Zeroconf.Instance(service, otherName, 8080, otherTarget, Map.empty, Seq(otherIp))
    ))
  }

  test("Cache-flush records replace an address following a restart") {
    val newIp = InetAddress.getByName("192.168.1.51").asInstanceOf[Inet4Address]
    val cache = MDNSDiscovery.Cache.empty
      .observe(response(Seq(ptr, srv, address)), Duration.Zero)
      .observe(response(Seq(address.copy(data = DnsARecordData(newIp)))), 2.seconds)
    assertEquals(cache.instances(service, 2.seconds), List(expected.copy(addresses = Seq(newIp))))
  }

  test("DNS names are compared case-insensitively with optional trailing dots") {
    val cache = MDNSDiscovery.Cache.empty.observe(response(Seq(
      ptr.copy(name = "_SSM._TCP.LOCAL.", data = DnsPTRRecordData(name.toUpperCase + ".")), srv, address
    )), Duration.Zero)
    assertEquals(cache.instances(service, Duration.Zero).map(_.addresses), List(Seq(ip)))
  }

  test("Expired and goodbye service pointers are removed") {
    val cache = MDNSDiscovery.Cache.empty.observe(response(Seq(ptr, srv, address)), Duration.Zero)
    assertEquals(cache.instances(service, 121.seconds), Nil)
    val goodbye = cache.observe(response(Seq(ptr.copy(ttl = Duration.Zero))), 2.seconds)
    assertEquals(goodbye.instances(service, 2.seconds), Nil)
  }

  test("Known answers in queries are not treated as service announcements") {
    val query = response(Seq(ptr, srv, address))
    val cache = MDNSDiscovery.Cache.empty.observe(query.copy(header = query.header.copy(`type` = DnsType.Query)), Duration.Zero)
    assertEquals(cache.instances(service, Duration.Zero), Nil)
  }

  test("Other service types are not exposed as mesh nodes") {
    val cache = MDNSDiscovery.Cache.empty.observe(response(Seq(ptr.copy(name = "_http._tcp.local"), srv, address)), Duration.Zero)
    assertEquals(cache.instances(service, Duration.Zero), Nil)
  }

  test("Malformed datagrams can be ignored without terminating the scan") {
    assert(MDNSDiscovery.decode(Chunk.array(Array[Byte](0, 1, 2))).isLeft)
  }
