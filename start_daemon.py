#!/usr/bin/python3
#
# Reads the YAML configuration and starts the paraevo daemon with matching
# command line arguments.
#
#   start_daemon.py [config_file] [--dry-run]
#
# The daemon replaces this process (exec), so a service manager such as
# systemd supervises and signals the daemon itself.
#
# When started by systemd (INVOCATION_ID is set) the "daemon" and "log_file"
# options are ignored: systemd keeps the process in the foreground and sends
# its output to the journal.
import os
import sys

import yaml

DEFAULT_BINARIES = ["/usr/bin/paraevo", "/opt/paraevo/paraevo"]
DEFAULT_CONFIGS = ["/etc/paraevo/paraevo.yaml", "/etc/paraevo.yaml"]


def fail(msg):
    print(msg, file=sys.stderr)
    sys.exit(1)


def main():
    argv = [a for a in sys.argv[1:] if a != "--dry-run"]
    dry_run = "--dry-run" in sys.argv[1:]

    if argv:
        config_file = argv[0]
    else:
        config_file = next((c for c in DEFAULT_CONFIGS if os.path.exists(c)), DEFAULT_CONFIGS[0])

    with open(config_file, "r") as f:
        config = yaml.safe_load(f) or {}

    under_systemd = "INVOCATION_ID" in os.environ

    if "binary_path" in config:
        binary_path = config["binary_path"]
    else:
        binary_path = next((b for b in DEFAULT_BINARIES if os.path.exists(b)), DEFAULT_BINARIES[0])

    args = [binary_path]

    if config.get("verbose") is True:
        args.append("-v")

    if config.get("daemon") is True and not under_systemd:
        args.append("-D")

    if "device" in config:
        args += ["-d", str(config["device"])]
    else:
        fail("Device not present in config!")

    mqtt = config.get("mqtt")
    if not mqtt:
        fail("No MQTT settings in config!")

    if "server" in mqtt:
        args.append("--mqtt_server=" + str(mqtt["server"]))
    else:
        fail("No MQTT server in config!")

    if "port" in mqtt:
        args.append("--mqtt_port=" + str(mqtt["port"]))

    if "topic" in mqtt:
        args.append("--mqtt_topic=" + str(mqtt["topic"]))

    if "login" in mqtt:
        args.append("--mqtt_login=" + str(mqtt["login"]))

    if "password" in mqtt:
        args.append("--mqtt_password=" + str(mqtt["password"]))

    if mqtt.get("retain") is True:
        args.append("-r")

    areas = config.get("areas")
    if not areas:
        fail("No area config!")

    for area in areas:
        if "num" not in area:
            fail("Area config does not have \"num\"!")
        if "zones" not in area:
            fail("Area config does not have zones!")
        args += ["-a", str(area["num"])]
        args += ["-z", ",".join(str(zone) for zone in area["zones"])]

    if config.get("user_code"):
        args += ["-u", str(config["user_code"])]

    if "status_period" in config:
        args += ["-S", str(config["status_period"])]

    if dry_run:
        print(" ".join(args))
        return

    if "log_file" in config and not under_systemd:
        fd = os.open(config["log_file"], os.O_WRONLY | os.O_CREAT | os.O_APPEND, 0o640)
        os.dup2(fd, 1)
        os.dup2(fd, 2)
        os.close(fd)

    sys.stdout.flush()
    os.execv(binary_path, args)


if __name__ == "__main__":
    main()
