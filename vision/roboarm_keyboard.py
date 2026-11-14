#!/usr/bin/env python3
import argparse
import curses
import sys
import time

try:
    import serial
except ImportError as exc:  # pragma: no cover - user guidance only
    raise SystemExit(
        "pyserial fehlt. Installiere es mit: python3 -m pip install pyserial"
    ) from exc


ARROW_TO_CMD = {
    curses.KEY_UP: "UP",
    curses.KEY_DOWN: "DOWN",
    curses.KEY_LEFT: "LEFT",
    curses.KEY_RIGHT: "RIGHT",
}

KEYBOARD_COMMANDS = {
    "W": "UP",
    "S": "DOWN",
    "A": "LEFT",
    "D": "RIGHT",
    "H": "H",
    "G": "G",
}

SHIFT_KEYS = {
    getattr(curses, "KEY_SLEFT", None),
    getattr(curses, "KEY_SRIGHT", None),
    getattr(curses, "KEY_SR", None),
    getattr(curses, "KEY_SF", None),
}


def send_command(ser, cmd: str) -> None:
    if ser is None or not ser.is_open:
        return
    ser.write((cmd + "\n").encode("utf-8"))
    ser.flush()


def should_stop_after_inactivity(active_keys, last_input_time, now, release_timeout):
    if not active_keys or last_input_time is None:
        return False

    if (now - last_input_time) >= release_timeout:
        active_keys.clear()
        return True

    return False


def is_quit_key(key) -> bool:
    return key == ord("Q")


def key_to_command(key):
    if key in ARROW_TO_CMD:
        return ARROW_TO_CMD[key]

    if key == ord(" "):
        return "SPACE"

    if key in SHIFT_KEYS:
        return "SHIFT"

    if isinstance(key, int):
        char = chr(key)
        if not char:
            return None
        normalized = char.upper()
        if normalized in KEYBOARD_COMMANDS:
            return KEYBOARD_COMMANDS[normalized]

    return None


def should_send_intermediate_stop(previous_cmd, new_cmd):
    if previous_cmd is None or new_cmd is None:
        return False
    if previous_cmd == new_cmd:
        return False
    return previous_cmd in {"UP", "DOWN", "LEFT", "RIGHT", "W", "S", "R", "F", "Q", "E", "A", "D", "G"} and new_cmd in {"UP", "DOWN", "LEFT", "RIGHT", "W", "S", "R", "F", "Q", "E", "A", "D", "G"}


def run(stdscr, port: str, baudrate: int) -> None:
    ser = serial.Serial(port, baudrate, timeout=0.1)
    ser.reset_input_buffer()
    ser.reset_output_buffer()

    curses.curs_set(0)
    stdscr.nodelay(True)
    stdscr.keypad(True)

    stdscr.addstr(0, 0, "RoboArm Keyboard Live Control")
    stdscr.addstr(1, 0, "W/A/S/D = X/Y-Bewegung | Space = Z+ | Shift = Z- | Q = Beenden | G = Grab | H = Hilfe")
    stdscr.addstr(3, 0, "Port: " + port)
    stdscr.refresh()

    last_cmd = "-"
    active_keys = {}
    last_input_time = None
    repeat_interval = 0.035
    release_timeout = 0.06

    while True:
        now = time.monotonic()
        key = stdscr.getch()

        if key != -1:
            if is_quit_key(key):
                break

            cmd = key_to_command(key)

            if cmd is not None:
                if should_send_intermediate_stop(last_cmd, cmd):
                    send_command(ser, "STOP")
                    active_keys.clear()
                    last_cmd = "STOP"
                    stdscr.addstr(5, 0, "Letzter Befehl: STOP      ")
                    stdscr.refresh()

                send_command(ser, cmd)
                active_keys[cmd] = now
                last_input_time = now
                last_cmd = cmd
                stdscr.addstr(5, 0, "Letzter Befehl: " + last_cmd.ljust(10))
                stdscr.refresh()

        for cmd, started_at in list(active_keys.items()):
            if now - started_at >= repeat_interval:
                send_command(ser, cmd)
                active_keys[cmd] = now
                last_input_time = now
                stdscr.addstr(5, 0, "Letzter Befehl: " + cmd.ljust(10))
                stdscr.refresh()

        if should_stop_after_inactivity(active_keys, last_input_time, now, release_timeout):
            send_command(ser, "STOP")
            active_keys.clear()
            last_input_time = None
            last_cmd = "STOP"
            stdscr.addstr(5, 0, "Letzter Befehl: STOP      ")
            stdscr.refresh()

        time.sleep(0.02)

    ser.close()


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Live-Tastensteuerung für den RoboArm über Serial")
    parser.add_argument("--port", default="/dev/ttyACM0", help="Serial-Port, z.B. /dev/ttyACM0 oder COM3")
    parser.add_argument("--baudrate", type=int, default=115200, help="Baudrate des ESP32")
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    try:
        curses.wrapper(run, args.port, args.baudrate)
    except serial.SerialException as exc:
        print(f"Serial-Port konnte nicht geöffnet werden: {args.port}")
        print(f"Fehler: {exc}")
        print("Prüfe, ob das Gerät angeschlossen ist und der richtige Port verwendet wird.")
        sys.exit(1)


if __name__ == "__main__":
    main()
