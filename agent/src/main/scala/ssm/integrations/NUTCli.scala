package ssm.integrations

import scala.util.{Try, Failure}

import cats.effect.*
import cats.implicits.*
import fs2.io.process.ProcessBuilder
import fs2.text

import ssm.Log.*


trait NUTCli:
  def fetchAll(ups: String): IO[List[NUTCli.NUTVariable]]
  def fetch(ups: String, variable: String): IO[Double]

object NUTCli:
  case class NUTVariable(name: String, value: Double)
  case class BadVariable(message: String) extends Throwable(message)
  private[integrations] case class CommandFailed(message: String) extends Throwable(message)
  private[integrations] case class CommandResult(exitCode: Int, stdout: String, stderr: String)

  private val MaxDiagnosticLength = 500

  def apply(): NUTCli =
    new NUTCliImpl(new Shell())

  private def truncate(text: String): String =
    if text.length <= MaxDiagnosticLength then text
    else s"${text.take(MaxDiagnosticLength)}... [truncated, ${text.length} characters]"

  private def quote(value: String): String =
    val escaped = value.flatMap {
      case '\\' => "\\\\"
      case '"' => "\\\""
      case '\n' => "\\n"
      case '\r' => "\\r"
      case '\t' => "\\t"
      case c => c.toString
    }
    s"\"${truncate(escaped)}\""

  private[integrations] class Shell():
      def exec(cmd: String, args: String*): IO[CommandResult] =
        ProcessBuilder(cmd, args.toList).spawn[IO].use { process =>
          (
            process.stdout.through(text.utf8.decode).compile.string,
            process.stderr.through(text.utf8.decode).compile.string,
            process.exitValue,
          ).parTupled.map { case (stdout, stderr, exitCode) =>
            CommandResult(exitCode, stdout, stderr)
          }
        }

  private[integrations] class NUTCliImpl(shell: Shell) extends NUTCli:
    private val log = getLogger

    private def parseValue(ups: String, variable: String, value: String): IO[Double] =
      val trimmed = value.trim
      if trimmed.isEmpty then
        IO.raiseError(BadVariable(
          s"NUT query for $ups, variable $variable succeeded but returned an empty value"
        ))
      else
        IO.fromTry(
          Try(trimmed.toDouble).orElse(Failure(BadVariable(
            s"Invalid NUT numeric value for $ups, variable $variable: ${quote(trimmed)}"
          )))
        )

    private def parseLine(ups: String, line: String): IO[NUTVariable] =
       line.split(":").map(_.trim) match {
         case Array(name, value) => parseValue(ups, name, value).map(NUTVariable(name, _))
         case _ => IO.raiseError(BadVariable(s"Could not parse variable: ${truncate(line)}"))
       }

    private def run(ups: String, variable: Option[String], cmd: String, args: String*): IO[CommandResult] =
      val target = variable.fold(ups)(v => s"$ups, variable $v")
      val command = (cmd :: args.toList).mkString(" ")

      shell.exec(cmd, args*)
        .flatTap { result =>
          log.debug(
            s"Command '$command' exited with ${result.exitCode}; " +
              s"stdout='${truncate(result.stdout.trim)}', stderr='${truncate(result.stderr.trim)}'"
          )
        }
        .handleErrorWith {
          case e: CommandFailed => IO.raiseError(e)
          case e =>
            val reason = Option(e.getMessage).getOrElse(e.getClass.getSimpleName)
            IO.raiseError(CommandFailed(
              s"NUT query failed for $target ($cmd could not be executed): $reason"
            ))
        }
        .flatMap { result =>
          if result.exitCode == 0 then IO.pure(result)
          else
            val diagnostic =
              if result.stderr.trim.nonEmpty then result.stderr.trim
              else if result.stdout.trim.nonEmpty then result.stdout.trim
              else "no diagnostic output"
            IO.raiseError(CommandFailed(
              s"NUT query failed for $target ($cmd exit ${result.exitCode}): ${truncate(diagnostic)}"
            ))
        }

    def fetchAll(ups: String): IO[List[NUTVariable]] =
      for
        result <- run(ups, None, "upsc", ups)
        variables <- result.stdout.trim.split("\n").toList.map(parseLine(ups, _)).sequence
      yield variables

    def fetch(ups: String, variable: String): IO[Double] =
      for
        result <- run(ups, Some(variable), "upsc", ups, variable)
        value <- parseValue(ups, variable, result.stdout)
      yield value
