package ssm.api

import cats.effect.*
import org.http4s.*
import org.http4s.dsl.io.*
import org.http4s.headers.`Content-Type`

import ssm.model.generated.*
import ssm.service.Node

object MetricsApi:

  private val contentType = `Content-Type`(MediaType.text.plain, Charset.`UTF-8`)

  private case class Metric(name: String, kind: String, help: String, line: String)

  def routes(node: Node) = HttpRoutes.of[IO] {

    case GET -> Root =>
      for
        data <- node.data
        resp <- Ok(render(data)).map(_.withContentType(contentType))
      yield resp

  }

  private def render(data: Data): String =
    val metrics = data.readings.flatMap(readingMetrics(data, _))
    metrics.map(_.name).distinct.map { name =>
      val group = metrics.filter(_.name == name)
      val head = group.head
      s"# HELP $name ${head.help}\n# TYPE $name ${head.kind}\n" + group.map(m => s"${m.line}\n").mkString
    }.mkString

  private def readingMetrics(data: Data, reading: Reading): List[Metric] =
    val base = s"ssm_${sanitize(reading.model)}_${sanitize(reading.`type`)}"
    val unit = sanitize(reading.value.unit)
    val value = if unit.isEmpty then base else s"${base}_$unit"
    val labels = labelsOf(data, reading)

    List(
      Metric(
        value,
        "gauge",
        s"""Current value of the "${escapeHelp(reading.name)}" reading.""",
        s"$value$labels ${formatNumber(reading.value.last)}"
      ),
      Metric(
        s"${base}_errors_total",
        "counter",
        s"""Total number of errors for the "${escapeHelp(reading.name)}" reading.""",
        s"${base}_errors_total$labels ${formatNumber(reading.errors.intValue)}"
      ),
      Metric(
        s"${base}_measurements_total",
        "counter",
        s"""Total number of measurements for the "${escapeHelp(reading.name)}" reading.""",
        s"${base}_measurements_total$labels ${formatNumber(reading.measurements.intValue)}"
      )
    )

  private def labelsOf(data: Data, reading: Reading): String =
    List(
      "group" -> data.group,
      "model" -> data.model,
      "name" -> data.name,
      "reading_name" -> reading.name,
      "status" -> reading.status
    ).map { case (key, value) => s"""$key="${escapeLabel(value)}"""" }.mkString("{", ",", "}")

  private def escapeLabel(value: String): String =
    value.replace("\\", "\\\\").replace("\"", "\\\"").replace("\n", "\\n")

  private def escapeHelp(value: String): String =
    value.replace("\\", "\\\\").replace("\n", "\\n")

  private def sanitize(value: String): String =
    value.toLowerCase(java.util.Locale.ROOT).replaceAll("[^a-z0-9_]+", "_").stripPrefix("_").stripSuffix("_")

  private def formatNumber(value: BigDecimal): String =
    value.bigDecimal.stripTrailingZeros.toPlainString

  private def formatNumber(value: Int): String =
    value.toString
