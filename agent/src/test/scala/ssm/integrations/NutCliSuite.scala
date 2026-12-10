package ssm.integrations

import cats.effect.*
import munit.*

class NUTCliSuite extends CatsEffectSuite:

  val ups = "usbhid@localhost"

  def shell(result: IO[NUTCli.CommandResult]): NUTCli.Shell =
    new NUTCli.Shell() {
      override def exec(cmd: String, args: String*): IO[NUTCli.CommandResult] =
        result
    }

  def successful(stdout: String, stderr: String = ""): NUTCli.Shell =
    shell(IO.pure(NUTCli.CommandResult(0, stdout, stderr)))

  def failed(exitCode: Int, stdout: String = "", stderr: String = ""): NUTCli.Shell =
    shell(IO.pure(NUTCli.CommandResult(exitCode, stdout, stderr)))

  def assertFailure[A](io: IO[A], expected: Throwable): IO[Unit] =
    io.attempt.map {
      case Left(error) => assertEquals(error, expected)
      case Right(value) => fail(s"Expected a failure, but got: $value")
    }

  val mockedShell = new NUTCli.Shell() {
    override def exec(cmd: String, args: String*): IO[NUTCli.CommandResult] =
      args.toList match {
        case `ups` :: Nil =>
          IO.pure(NUTCli.CommandResult(0, """
          |battery.charge: 100
          |battery.charge.low: 10
          |battery.charge.warning: 20
          |""".stripMargin, ""))
        case `ups` :: "battery.charge" :: Nil =>
          IO.pure(NUTCli.CommandResult(0, "100\n", ""))
        case _ =>
          IO.pure(NUTCli.CommandResult(0, "Error: old-style variable names are not supported\n", ""))
      }
  }

  val missingUpscShell = new NUTCli.Shell() {
    override def exec(cmd: String, args: String*): IO[NUTCli.CommandResult] =
      IO.raiseError(new java.io.IOException(
        "Cannot run program \"upsc\": error=2, No such file or directory"
      ))
  }

  val cli = new NUTCli.NUTCliImpl(mockedShell)

  test("Fetches all the variables.") {
    cli.fetchAll(ups).map { result =>
      assertEquals(result, List(
        NUTCli.NUTVariable("battery.charge", 100),
        NUTCli.NUTVariable("battery.charge.low", 10),
        NUTCli.NUTVariable("battery.charge.warning", 20)
      ))
    }
  }

  test("Handles a failed command when fetching all variables.") {
    val cli = new NUTCli.NUTCliImpl(failed(1, stderr = "Error: Driver not connected\n"))

    assertFailure(cli.fetchAll(ups), NUTCli.CommandFailed(
      "NUT query failed for usbhid@localhost (upsc exit 1): Error: Driver not connected"
    ))
  }

  test("Fetches the right variable.") {
    cli.fetch(ups, "battery.charge").map { result =>
      assertEquals(result, 100.0)
    }
  }

  test("Handles invalid variable names.") {
    assertFailure(cli.fetch(ups, "battery.charge.dunno"), NUTCli.BadVariable(
      "Invalid NUT numeric value for usbhid@localhost, variable battery.charge.dunno: " +
        "\"Error: old-style variable names are not supported\""
    ))
  }

  test("Accepts surrounding whitespace and trailing newlines.") {
    val cli = new NUTCli.NUTCliImpl(successful("  \n 100 \n\n"))

    cli.fetch(ups, "battery.charge").map { result =>
      assertEquals(result, 100.0)
    }
  }

  test("Accepts numeric output accompanied by stderr warnings.") {
    val cli = new NUTCli.NUTCliImpl(successful("100\n", "Warning: something is odd\n"))

    cli.fetch(ups, "battery.charge").map { result =>
      assertEquals(result, 100.0)
    }
  }

  test("Reports a nonzero exit with stderr and empty stdout.") {
    val cli = new NUTCli.NUTCliImpl(failed(1, stderr = "Error: Driver not connected\n"))

    assertFailure(cli.fetch(ups, "battery.charge"), NUTCli.CommandFailed(
      "NUT query failed for usbhid@localhost, variable battery.charge " +
        "(upsc exit 1): Error: Driver not connected"
    ))
  }

  test("Reports a nonzero exit with no diagnostic output.") {
    val cli = new NUTCli.NUTCliImpl(failed(2))

    assertFailure(cli.fetch(ups, "battery.charge"), NUTCli.CommandFailed(
      "NUT query failed for usbhid@localhost, variable battery.charge " +
        "(upsc exit 2): no diagnostic output"
    ))
  }

  test("Uses stdout as diagnostic context when stderr is empty.") {
    val cli = new NUTCli.NUTCliImpl(failed(1, stdout = "Error: old-style variable names are not supported\n"))

    assertFailure(cli.fetch(ups, "battery.charge"), NUTCli.CommandFailed(
      "NUT query failed for usbhid@localhost, variable battery.charge " +
        "(upsc exit 1): Error: old-style variable names are not supported"
    ))
  }

  test("Reports an empty successful value.") {
    val cli = new NUTCli.NUTCliImpl(successful("\n"))

    assertFailure(cli.fetch(ups, "battery.charge"), NUTCli.BadVariable(
      "NUT query for usbhid@localhost, variable battery.charge succeeded but returned an empty value"
    ))
  }

  test("Reports a malformed successful value.") {
    val cli = new NUTCli.NUTCliImpl(successful("unexpected text\n"))

    assertFailure(cli.fetch(ups, "battery.charge"), NUTCli.BadVariable(
      "Invalid NUT numeric value for usbhid@localhost, variable battery.charge: \"unexpected text\""
    ))
  }

  test("Reports a launch failure as an execution failure.") {
    val cli = new NUTCli.NUTCliImpl(missingUpscShell)

    assertFailure(cli.fetch(ups, "battery.charge"), NUTCli.CommandFailed(
      "NUT query failed for usbhid@localhost, variable battery.charge " +
        "(upsc could not be executed): Cannot run program \"upsc\": " +
        "error=2, No such file or directory"
    ))
  }

  test("Bounds long diagnostic output.") {
    val cli = new NUTCli.NUTCliImpl(failed(1, stderr = "x" * 1000))

    cli.fetch(ups, "battery.charge").attempt.map {
      case Left(error) =>
        assert(error.getMessage.contains("[truncated, 1000 characters]"))
        assert(error.getMessage.length < 700)
      case Right(value) => fail(s"Expected a failure, but got: $value")
    }
  }
