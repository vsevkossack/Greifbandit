#!/usr/bin/env python3
import argparse
import glob
import os
import struct
import sys
import time

try:
    import serial
except ImportError as exc:
    raise SystemExit("pyserial fehlt. Installiere es mit: python3 -m pip install pyserial") from exc

JS_EVENT_FORMAT = "IhBB"
JS_EVENT_SIZE = struct.calcsize(JS_EVENT_FORMAT)
JS_EVENT_BUTTON = 0x01
JS_EVENT_AXIS = 0x02
JS_EVENT_INIT = 0x80

BUTTON_COMMANDS = {
    0: "GRIPPER_OPEN",
    1: "WRIST_NEGATIVE",
    2: "GRIPPER_CLOSE",
    3: "WRIST_POSITIVE",
    4: "SHOULDER_UP",
    5: "ELBOW_UP",
    6: "SHOULDER_DOWN",
    7: "ELBOW_DOWN",
    8: "MODE",
    9: "HOME",
}


def normalize_axis(value: int, deadzone: int = 1800) -> int:
    # Die Achse wird für die Steuerung auf drei Zustände reduziert:
    # -1 = negative Richtung, 0 = Totzone/zurück in Mittelstellung,
    # +1 = positive Richtung.
    if abs(value) < deadzone:
        return 0
    return 1 if value > 0 else -1


def find_joysticks() -> list[str]:
    return sorted(glob.glob("/dev/input/js*"))


def read_js_event(device) -> tuple[int, int, int, int] | None:
    data = device.read(JS_EVENT_SIZE)
    if len(data) != JS_EVENT_SIZE:
        return None
    return struct.unpack(JS_EVENT_FORMAT, data)


def run_diagnostic(devices: list[str]) -> None:
    handles = [open(path, "rb", buffering=0) for path in devices]
    print("Joystick-Diagnose. Bewegungen und Tasten auslösen, Strg+C zum Beenden.", flush=True)
    print("Geräte:", ", ".join(devices), flush=True)
    print("Format: js<Geräteindex>: TASTE <Code>: <1=gedrückt/0=losgelassen> bzw. ACHSE <Code>: <Wert>", flush=True)
    try:
        import selectors
        selector = selectors.DefaultSelector()
        for index, handle in enumerate(handles):
            selector.register(handle, selectors.EVENT_READ, index)

        while True:
            for key, _ in selector.select(timeout=0.2):
                device_index = key.data
                event = read_js_event(key.fileobj)
                if event is None:
                    continue
                _, value, event_type, number = event
                if event_type & JS_EVENT_INIT:
                    continue
                if event_type & JS_EVENT_AXIS:
                    print(f"js{device_index}: ACHSE {number}: {value}", flush=True)
                elif event_type & JS_EVENT_BUTTON:
                    state = "gedrückt" if value else "losgelassen"
                    print(f"js{device_index}: TASTE {number}: {value} ({state})", flush=True)
                else:
                    print(f"js{device_index}: UNBEKANNT {number}: {value}", flush=True)
    except KeyboardInterrupt:
        print("\nDiagnose beendet")
    finally:
        for handle in handles:
            handle.close()


SERVO_NAMES = [
    "Greifer",
    "Handgelenk",
    "Ellbogen",
    "Schulter",
    "SchulterDrehen",
]
SERVO_PHYSICAL_INDEXES = [0, 1, 2, 4, 5]
SERVO_LIMITS: dict[int, tuple[int, int]] = {
    0: (0, 180),
    1: (0, 180),
    2: (0, 180),
    3: (0, 180),
    4: (0, 180),
}


def clamp_servo_angle(index: int, angle: int) -> int:
    low, high = SERVO_LIMITS[index]
    return max(low, min(high, angle))


def servo_limit_index(physical_index: int) -> int:
    return SERVO_PHYSICAL_INDEXES.index(physical_index)


def select_next_servo(current: int, delta: int) -> int:
    return (current + delta) % len(SERVO_NAMES)


def build_single_motor_command(index: int, angle: int) -> str:
    angle = clamp_servo_angle(index, angle)
    physical_index = SERVO_PHYSICAL_INDEXES[index]
    return f"M {physical_index} {angle}"


def toggle_control_mode(current_mode: str) -> str:
    return "ARM" if current_mode == "DRIVE" else "DRIVE"


def build_drive_command(throttle: int, steering: int = 0) -> str:
    if steering < 0:
        if throttle < 0:
            return "DRIVE_FL"
        if throttle > 0:
            return "DRIVE_BL"
        return "DRIVE_L"
    if steering > 0:
        if throttle < 0:
            return "DRIVE_FR"
        if throttle > 0:
            return "DRIVE_BR"
        return "DRIVE_R"
    if throttle < 0:
        return "DRIVE_F"
    if throttle > 0:
        return "DRIVE_B"
    return "STOP"


def build_shoulder_axis_command(axis: int, angle: int) -> str:
    servo_index = 4 if axis == 0 else 3
    angle = clamp_servo_angle(servo_index, angle)
    physical_index = 5 if axis == 0 else 4
    return f"M {physical_index} {angle}"


def should_send_drive_command(last_command: str | None, command: str, repeat: bool = False) -> bool:
    if command == "STOP":
        return repeat is False and last_command != "STOP"
    if repeat:
        return True
    return last_command != command


def run_controller(devices: list[str], port: str, baudrate: int, repeat_interval: float) -> None:
    handles = [open(path, "rb", buffering=0) for path in devices]
    ser = None
    last_esp_warning = 0.0
    last_reconnect_attempt = 0.0

    def warn_esp_disconnected(now: float, force: bool = False) -> None:
        nonlocal last_esp_warning
        if force or now - last_esp_warning >= 5.0:
            print(f"WARNUNG: ESP32 nicht verbunden ({port}). Warte auf Wiederverbindung...", flush=True)
            last_esp_warning = now

    def connect_esp(now: float, report_success: bool = False) -> bool:
        nonlocal ser, last_reconnect_attempt
        if ser is not None:
            return True
        if now - last_reconnect_attempt < 1.0:
            return False
        last_reconnect_attempt = now
        try:
            ser = serial.Serial(port, baudrate, timeout=0.1)
            if report_success:
                print(f"ESP32 verbunden: {port}", flush=True)
            return True
        except (serial.SerialException, OSError):
            ser = None
            warn_esp_disconnected(now)
            return False

    axis_states: dict[tuple[int, int], int] = {}
    last_axis_repeat: dict[tuple[int, int], float] = {}
    wheel_throttle: dict[int, int] = {}
    wheel_steering: dict[int, int] = {}
    arm_angles: dict[int, int | None] = {0: None, 1: None, 2: None, 4: None, 5: None}
    arm_owner: tuple[str, int, int] | None = None
    control_mode = "DRIVE"
    last_drive_command: str | None = None

    print("RoboArm Fahr- und Armsteuerung")
    print("Geräte:", ", ".join(devices))
    print("Modus: FAHREN | Achse 0: Drehen | Achse 1: Fahren | Taste 8: Modus wechseln")
    print("Arm-Modus: Achse 0 = SchulterDrehen | Achse 1 unbelegt")
    print("Arm-Tasten: 0/2 Greifer | 1/3 Handgelenk | 4/6 Schulter | 5/7 Ellbogen | 9: HOME")

    def send(cmd: str) -> None:
        nonlocal ser
        if ser is None:
            warn_esp_disconnected(time.monotonic())
            return
        try:
            ser.write((cmd + "\n").encode("ascii"))
            ser.flush()
            if cmd.startswith("M ") or cmd.startswith("S ") or cmd.startswith("DRIVE_") or cmd in ("HOME", "STOP"):
                print(f"SENDE: {cmd}")
        except (serial.SerialException, OSError):
            try:
                ser.close()
            except OSError:
                pass
            ser = None
            warn_esp_disconnected(time.monotonic(), force=True)

    def send_drive(cmd: str, repeat: bool = False) -> None:
        nonlocal last_drive_command
        if should_send_drive_command(last_drive_command, cmd, repeat):
            send(cmd)
            last_drive_command = cmd

    def move_arm_motor(physical_index: int, direction: int, now: float | None = None) -> bool:
        # direction bleibt absichtlich klein und zeitlos: Die Achse liefert
        # -1/+1 (bzw. 0), damit der letzte bekannte Sollwinkel um einen festen
        # Schritt verändert werden kann.
        current = arm_angles[physical_index]
        if current is None:
            print(f"Warte auf HOME; Servo {physical_index} hat keinen bekannten Sollwinkel.", flush=True)
            return False
        servo_index = servo_limit_index(physical_index)
        angle = clamp_servo_angle(servo_index, current + direction * 5)
        arm_angles[physical_index] = angle
        send(f"M {physical_index} {angle}")
        return True

    def set_home() -> None:
        # Das Kommando wird zuerst an den ESP32 gesendet. Diese Antwort ist
        # jedoch keine Sollwinkel-Rückmeldung; sie bestätigt nur die Ausführung.
        send("HOME")
        # Das Python-Armeprogramm merkt sich die Sollwinkel für spätere relative
        # Schritte ("aktuell + 5°"). Nach HOME sind diese bekannten Sollwerte
        # deshalb 90°; der ESP32 kann einzelne Hardware-Grenzen weiterhin
        # anders begrenzen.
        for physical_index in arm_angles:
            arm_angles[physical_index] = 90
        print("Home: alle Servos auf 90°.", flush=True)

    def send_gripper_step(direction: int) -> bool:
        current = arm_angles[0]
        if current is None:
            print("Warte auf HOME; Greifer hat keinen bekannten Sollwinkel.", flush=True)
            return False
        angle = clamp_servo_angle(0, current + direction * 5)
        arm_angles[0] = angle
        send(f"M 0 {angle}")
        return True

    try:
        import selectors
        selector = selectors.DefaultSelector()
        for index, handle in enumerate(handles):
            selector.register(handle, selectors.EVENT_READ, index)

        connect_esp(time.monotonic(), report_success=True)
        while True:
            now = time.monotonic()

            if ser is not None:
                try:
                    if ser.in_waiting:
                        response = ser.readline().decode("ascii", errors="replace").strip()
                        if response:
                            print(f"ESP32: {response}")
                except (serial.SerialException, OSError):
                    try:
                        ser.close()
                    except OSError:
                        pass
                    ser = None
                    warn_esp_disconnected(now, force=True)
            else:
                connect_esp(now)

            for key, _ in selector.select(timeout=0.02):
                device_index = key.data
                event = read_js_event(key.fileobj)
                if event is None:
                    continue

                _, value, event_type, number = event
                if event_type & JS_EVENT_INIT:
                    continue

                if event_type & JS_EVENT_AXIS:
                    # normalize_axis() übersetzt den groben Linux-Achsenwert in eine
                    # Richtung. Dieser Wert wird sowohl für Sofortaktionen als auch
                    # für das Wiederholen gehalten, solange die Achse nicht 0 ist.
                    direction = normalize_axis(value)
                    if control_mode == "DRIVE" and number in (0, 1):
                        axis_states[(device_index, number)] = direction
                        last_axis_repeat[(device_index, number)] = now
                        if number == 0:
                            wheel_steering[device_index] = direction
                        else:
                            wheel_throttle[device_index] = direction
                        send_drive(build_drive_command(
                            wheel_throttle.get(device_index, 0),
                            wheel_steering.get(device_index, 0),
                        ))
                    elif control_mode == "ARM" and number == 0:
                        # arm_owner ist kein Hardware-Besitzer, sondern eine
                        # Sperrkennung für die Bedienquelle. Nur die Achse bzw.
                        # Taste, die arm_owner gesetzt hat, darf gleichzeitig weitere
                        # Armbewegungen auslösen.
                        axis_owner = ("axis", device_index, number)
                        if direction and (arm_owner is None or arm_owner == axis_owner):
                            arm_owner = axis_owner
                            axis_states[(device_index, number)] = direction
                            last_axis_repeat[(device_index, number)] = now
                            move_arm_motor(5, direction)
                        else:
                            axis_states.pop((device_index, number), None)
                            last_axis_repeat.pop((device_index, number), None)
                            if arm_owner == axis_owner:
                                arm_owner = None
                    elif control_mode == "ARM" and number == 1:
                        axis_states.pop((device_index, number), None)
                        last_axis_repeat.pop((device_index, number), None)

                elif event_type & JS_EVENT_BUTTON:
                    if number == 8 and value:
                        control_mode = toggle_control_mode(control_mode)
                        send_drive("STOP")
                        wheel_throttle.clear()
                        wheel_steering.clear()
                        axis_states.clear()
                        arm_owner = None
                        print(f"Steuerungsmodus: {control_mode}")
                        print("Modus: FAHREN" if control_mode == "DRIVE" else "Modus: ARM-MOTOREN")
                    elif control_mode == "ARM" and number == 9 and value:
                        arm_owner = None
                        set_home()
                    elif control_mode == "ARM" and number in (0, 1, 2, 3, 4, 5, 6, 7):
                        key = (device_index, number)
                        button_owner = ("button", device_index, number)
                        if value:
                            # arm_owner verhindert, dass Achse und Taste oder mehrere
                            # Tasten gleichzeitig widersprüchliche Armbewegungen
                            # beauftragen. Beim Loslassen gibt die gleiche Quelle die
                            # Sperre wieder frei.
                            if arm_owner is not None and arm_owner != button_owner:
                                continue
                            arm_owner = button_owner
                            if number == 0:
                                send_gripper_step(-1)
                            elif number == 2:
                                send_gripper_step(1)
                            elif number == 1:
                                move_arm_motor(1, -1, now)
                            elif number == 3:
                                move_arm_motor(1, 1, now)
                            elif number == 4:
                                move_arm_motor(4, 1, now)
                            elif number == 6:
                                move_arm_motor(4, -1, now)
                            elif number == 5:
                                move_arm_motor(2, 1, now)
                            elif number == 7:
                                move_arm_motor(2, -1, now)
                        else:
                            if arm_owner == button_owner:
                                arm_owner = None

            for (device_index, axis), direction in list(axis_states.items()):
                if arm_owner != ("axis", device_index, axis):
                    continue
                if now - last_axis_repeat[(device_index, axis)] >= repeat_interval:
                    if control_mode == "DRIVE" and axis in (0, 1):
                        send_drive(build_drive_command(
                            wheel_throttle.get(device_index, 0),
                            wheel_steering.get(device_index, 0),
                        ), repeat=True)
                    elif control_mode == "ARM" and axis == 0 and direction:
                        move_arm_motor(5, direction)
                    last_axis_repeat[(device_index, axis)] = now

    except KeyboardInterrupt:
        print("\nEinzelmotor-Steuerung beendet")
    finally:
        if ser is not None:
            send_drive("STOP")
            ser.close()
        for handle in handles:
            handle.close()


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Twin USB Joystick zur Steuerung des RoboArm")
    parser.add_argument("--device", action="append", help="Joystick-Gerät, z.B. /dev/input/js0")
    parser.add_argument("--port", default="/dev/ttyACM0")
    parser.add_argument("--baudrate", type=int, default=115200)
    parser.add_argument("--repeat", type=float, default=0.08, help="Wiederholungsabstand in Sekunden")
    parser.add_argument("--diagnose", action="store_true", help="Achsen und Tasten anzeigen")
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    devices = args.device or find_joysticks()
    if not devices:
        print("Kein Joystick gefunden. Prüfe /dev/input/js* und USB-Verbindung.")
        sys.exit(1)

    missing = [path for path in devices if not os.path.exists(path)]
    if missing:
        print("Joystick-Geräte nicht gefunden:", ", ".join(missing))
        sys.exit(1)

    if args.diagnose:
        run_diagnostic(devices)
        return

    run_controller(devices, args.port, args.baudrate, args.repeat)


if __name__ == "__main__":
    main()
