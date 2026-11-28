package ssm.service

import cats.effect.*
import cats.implicits.*
import munit.*
import fs2.Stream
import fr.davit.scout.Zeroconf

import scala.concurrent.duration.*

import java.net.InetAddress

class MDNSSuite extends CatsEffectSuite:
  def mockMDNS(instances: List[Zeroconf.Instance]): MDNS.MDNSImpl =
    new MDNS.MDNSImpl("test", "service"):
        override def scanStream: Stream[IO, Zeroconf.Instance] =
          Stream.emits(instances)

  test("Should respond with an empty node list initially") {
    val mdns = mockMDNS(List.empty)

    mdns.nodes.map { nodes =>
      assertEquals(nodes, Set.empty[MDNS.Node])
    }
  }

  test("Should respond with a list of nodes collected during scanning") {
    val service = Zeroconf.Service("name", "service")
    val mdns = mockMDNS(List(
      Zeroconf.Instance(service, "cloudflare", 23, "cloudflare", Map.empty, Seq(InetAddress.getByName("1.1.1.1"))),
      Zeroconf.Instance(service, "google", 5, "google", Map.empty, Seq(InetAddress.getByName("8.8.8.8"))),
    ))
    val expected = Set(
      MDNS.Node("google", 5, InetAddress.getByName("8.8.8.8")),
      MDNS.Node("cloudflare", 23, InetAddress.getByName("1.1.1.1")),
    )

    for
      emitted <- mdns.scannerStream(100.millis).take(1).compile.lastOrError
      stored <- mdns.nodes
    yield {
      assertEquals(emitted, expected)
      assertEquals(stored, expected)
    }
  }

  test("An unresolved instance does not discard valid nodes or stop future scans") {
    val service = Zeroconf.Service("name", "service")
    val address = InetAddress.getByName("192.168.1.50")
    val mdns = mockMDNS(List(
      Zeroconf.Instance(service, "unresolved", 80, "unresolved.local", Map.empty, Seq.empty),
      Zeroconf.Instance(service, "device", 80, "device.local", Map.empty, Seq(address)),
    ))
    val expected = Set(MDNS.Node("device.local", 80, address))

    for
      emitted <- mdns.scannerStream(100.millis).take(2).compile.toList
      stored <- mdns.nodes
    yield {
      assertEquals(emitted, List(expected, expected))
      assertEquals(stored, expected)
    }
  }

  test("A newer address replaces a host's old address after reflashing") {
    val service = Zeroconf.Service("name", "service")
    val oldAddress = InetAddress.getByName("192.168.1.50")
    val newAddress = InetAddress.getByName("192.168.1.51")
    val mdns = mockMDNS(List(
      Zeroconf.Instance(service, "device", 80, "Device.local.", Map.empty, Seq(oldAddress)),
      Zeroconf.Instance(service, "device", 80, "device.local", Map.empty, Seq(newAddress)),
    ))
    mdns.scannerStream(100.millis).take(1).compile.lastOrError.map { nodes =>
      assertEquals(nodes, Set(MDNS.Node("device.local", 80, newAddress)))
    }
  }

  test("IPv4 is preferred to an advertised link-local IPv6 address") {
    val service = Zeroconf.Service("name", "service")
    val ipv4 = InetAddress.getByName("192.168.1.50")
    val mdns = mockMDNS(List(
      Zeroconf.Instance(service, "device", 80, "device.local", Map.empty, Seq(InetAddress.getByName("fe80::1"), ipv4)),
    ))
    mdns.scannerStream(100.millis).take(1).compile.lastOrError.map { nodes =>
      assertEquals(nodes, Set(MDNS.Node("device.local", 80, ipv4)))
    }
  }

  test("A failed scan preserves the previous mesh and retries") {
    val service = Zeroconf.Service("name", "service")
    val first = Zeroconf.Instance(service, "first", 80, "first.local", Map.empty, Seq(InetAddress.getByName("192.168.1.50")))
    val second = first.copy(name = "second", target = "second.local")

    for
      scans <- Ref.of[IO, Int](0)
      mdns = new MDNS.MDNSImpl("test", "service"):
        override def scanStream: Stream[IO, Zeroconf.Instance] =
          Stream.eval(scans.getAndUpdate(_ + 1)).flatMap {
            case 0 => Stream.emit(first)
            case 1 => Stream.raiseError[IO](new RuntimeException("network interface restarted"))
            case _ => Stream.emit(second)
          }
      emitted <- mdns.scannerStream(250.millis).take(3).compile.toList
    yield {
      val firstNodes = Set(MDNS.Node(first.target, first.port, first.addresses.head))
      val secondNodes = Set(MDNS.Node(second.target, second.port, second.addresses.head))
      assertEquals(emitted, List(firstNodes, firstNodes, secondNodes))
    }
  }

  test("Hosts absent from a subsequent successful scan are removed") {
    val service = Zeroconf.Service("name", "service")
    val instance = Zeroconf.Instance(service, "device", 80, "device.local", Map.empty, Seq(InetAddress.getByName("192.168.1.50")))
    for
      scans <- Ref.of[IO, Int](0)
      mdns = new MDNS.MDNSImpl("test", "service"):
        override def scanStream: Stream[IO, Zeroconf.Instance] =
          Stream.eval(scans.getAndUpdate(_ + 1)).flatMap {
            case 0 => Stream.emit(instance)
            case _ => Stream.empty
          }
      emitted <- mdns.scannerStream(100.millis).take(2).compile.toList
    yield {
      assertEquals(emitted.head, Set(MDNS.Node(instance.target, instance.port, instance.addresses.head)))
      assertEquals(emitted.last, Set.empty[MDNS.Node])
    }
  }

  test("Should handle Zeroconf registration errors") {
    var errorCount = 0

    val mdns = new MDNS.MDNSImpl("test", "service"):
        override def registerStream(name: String, port: Int, ttl: FiniteDuration): Stream[IO, Unit] =
          Stream.unit.flatMap { _ =>
            errorCount = errorCount + 1
            Stream.raiseError(new Throwable("Oops!"))
          }

    val expected = 5

    for
      _ <- mdns.responderStream("test", 8080, 1.minute, 10.millis).take(expected).compile.toVector
    yield {
      assertEquals(errorCount, expected)
    }
  }
