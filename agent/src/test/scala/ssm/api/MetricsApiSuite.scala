package ssm.api

import cats.effect.*
import cats.syntax.all.*
import org.http4s.*
import org.http4s.implicits.*
import ssm.domain.{ObservableReading, Sampler}
import ssm.model.generated.*
import ssm.service.Node

import scala.concurrent.duration.FiniteDuration

class MetricsApiSuite extends munit.CatsEffectSuite:
  val request = Request[IO](Method.GET, uri"/")

  def mockReading(
      model: String,
      `type`: String,
      name: String,
      unit: String,
      value: Double,
      errorCount: Int,
      measurementCount: Int
  ): ObservableReading =
    val s = new Sampler:
      def sampler(samplingInterval: FiniteDuration, windowSize: Int): Resource[IO, Unit] =
        Resource.eval(IO.unit)

      def status: IO[Sampler.Status] =
        IO.pure(Sampler.Status.Ok)

      def stats: IO[Sampler.Stats] =
        IO.pure(Sampler.Stats(value, value, 0, 1, value, value, measurementCount))

      def errors: IO[Sampler.Errors] =
        IO.pure(Sampler.Errors(errorCount, ""))

    new ObservableReading.ObservableReadingImpl(model, `type`, name, unit, 0, 100, Map.empty, s)

  def mockNode(rs: List[ObservableReading]): Node =
    new Node:
      def observer: Resource[IO, Unit] =
        Resource.never

      def readings: IO[List[Reading]] =
        rs.map(_.reading).sequence

      def data: IO[Data] =
        readings.map(Data("desktop", "PiWM", "Scala Agent", _))

  test("Handles empty data") {
    MetricsApi.routes(mockNode(List.empty)).orNotFound.run(request).flatMap { response =>
      assertEquals(response.status, Status.Ok)
      response.as[String].map { body =>
        assertEquals(body, "")
      }
    }
  }

  test("Exposes the value and counters with labels") {
    val reading = mockReading("nut", "battery.charge", "UPS Battery", "%", 87, 0, 12345)
    MetricsApi.routes(mockNode(List(reading))).orNotFound.run(request).flatMap { response =>
      assertEquals(response.status, Status.Ok)
      assertEquals(response.contentType.map(_.mediaType), Some(MediaType.text.plain))
      response.as[String].map { body =>
        assert(body.contains("# TYPE ssm_nut_battery_charge gauge"))
        assert(body.contains(
          """ssm_nut_battery_charge{group="PiWM",model="desktop",name="Scala Agent",reading_name="UPS Battery",status="ok"} 87"""
        ))
        assert(body.contains("# TYPE ssm_nut_battery_charge_errors_total counter"))
        assert(body.contains(
          """ssm_nut_battery_charge_errors_total{group="PiWM",model="desktop",name="Scala Agent",reading_name="UPS Battery",status="ok"} 0"""
        ))
        assert(body.contains(
          """ssm_nut_battery_charge_measurements_total{group="PiWM",model="desktop",name="Scala Agent",reading_name="UPS Battery",status="ok"} 12345"""
        ))
      }
    }
  }

  test("Appends the sanitized unit as a suffix") {
    val reading = mockReading("network-ups-tools", "battery.voltage", "UPS Battery", "V", 13.1, 2, 5)
    MetricsApi.routes(mockNode(List(reading))).orNotFound.run(request).flatMap { response =>
      response.as[String].map { body =>
        assert(body.contains("# TYPE ssm_network_ups_tools_battery_voltage_v gauge"))
        assert(body.contains(
          """ssm_network_ups_tools_battery_voltage_v{group="PiWM",model="desktop",name="Scala Agent",reading_name="UPS Battery",status="ok"} 13.1"""
        ))
      }
    }
  }

  test("Deduplicates the type lines per metric") {
    val readings = List(
      mockReading("currency", "PLN", "USD", "PLN", 3.79, 0, 1),
      mockReading("currency", "PLN", "EUR", "PLN", 4.30, 0, 1)
    )
    MetricsApi.routes(mockNode(readings)).orNotFound.run(request).flatMap { response =>
      response.as[String].map { body =>
        assertEquals(body.split("# TYPE ssm_currency_pln_pln gauge").length, 2)
        assert(body.contains(
          """ssm_currency_pln_pln{group="PiWM",model="desktop",name="Scala Agent",reading_name="USD",status="ok"} 3.79"""
        ))
        assert(body.contains(
          """ssm_currency_pln_pln{group="PiWM",model="desktop",name="Scala Agent",reading_name="EUR",status="ok"} 4.3"""
        ))
      }
    }
  }

  test("Doesn't handle other requests") {
    val request = Request[IO](Method.GET, uri"/mesh")
    MetricsApi.routes(mockNode(List.empty)).orNotFound.run(request).map { response =>
      assertEquals(response.status, Status.NotFound)
    }
  }
