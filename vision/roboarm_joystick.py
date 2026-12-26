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
    0: "OPEN",
    1: "CLOSE",
    2: "GRIP",
    3: "RELEASE",
    4: "HOME",
    5: "STOP",
}


def normalize_axis(value: int, deadzone: int = 1800) -> int:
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
    "Ellbogen 1",
    "Schulter",
    "Schulter drehen",
]
SERVO_PHYSICAL_INDEXES = [0, 1, 2, 4, 5]
SERVO_LIMITS = [(0, 180), (0, 180), (0, 180), (0, 180), (0, 180)]


def clamp_servo_angle(index: int, angle: int) -> int:
    low, high = SERVO_LIMITS[index]
    return max(low, min(high, angle))


def select_next_servo(current: int, delta: int) -> int:
    return (current + delta) % len(SERVO_NAMES)


def build_single_motor_command(index: int, angle: int) -> str:
    physical_index = SERVO_PHYSICAL_INDEXES[index]
    return f"M {physical_index} {clamp_servo_angle(index, angle)}"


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
    physical_index = 5 if axis == 0 else 4
    servo_index = 4 if axis == 0 else 3
    return f"M {physical_index} {clamp_servo_angle(servo_index, angle)}"


def should_send_drive_command(last_command: str | None, command: str, repeat: bool = False) -> bool:
    if command == "STOP":
        return repeat is False and last_command != "STOP"
    if repeat:
        return True
    return last_command != command


def run_controller(devices: list[str], port: str, baudrate: int, repeat_interval: float) -> None:
    ser = serial.Serial(port, baudrate, timeout=0.1)
    handles = [open(path, "rb", buffering=0) for path in devices]

    axis_states: dict[tuple[int, int], int] = {}
    last_axis_repeat: dict[tuple[int, int], float] = {}
    arm_button_states: dict[tuple[int, int], int] = {}
    arm_button_repeat: dict[tuple[int, int], float] = {}
    wheel_throttle: dict[int, int] = {}
    wheel_steering: dict[int, int] = {}
    arm_angles = {0: 90, 1: 90, 2: 90, 4: 90}
    control_mode = "DRIVE"
    last_drive_command: str | None = None

    print("RoboArm Fahr- und Armsteuerung")
    print("Geräte:", ", ".join(devices))
    print("Modus: FAHREN | Achse 0/1: Drehen/Fahren | Taste 8: Arm-Modus")
    print("Arm-Modus: Achse 0 = Plattform drehen | 0/2 Greifer | 1/3 Handgelenk | 4/6 Schulter | 5/7 Ellbogen")

    def send(cmd: str) -> None:
        ser.write((cmd + "\n").encode("ascii"))
        ser.flush()
        if cmd.startswith("M ") or cmd.startswith("DRIVE_"):
            print(f"SENDE: {cmd}")

    def send_drive(cmd: str, repeat: bool = False) -> None:
        nonlocal last_drive_command
        if should_send_drive_command(last_drive_command, cmd, repeat):
            send(cmd)
            last_drive_command = cmd

    def move_arm_motor(physical_index: int, direction: int) -> None:
        servo_index = physical_index
        angle = clamp_servo_angle(
            servo_index,
            arm_angles[physical_index] + direction * 3,
        )
        arm_angles[physical_index] = angle
        send(f"M {physical_index} {angle}")

    try:
        import selectors
        selector = selectors.DefaultSelector()
        for index, handle in enumerate(handles):
            selector.register(handle, selectors.EVENT_READ, index)

        while True:
            now = time.monotonic()

            if ser.in_waiting:
                response = ser.readline().decode("ascii", errors="replace").strip()
                if response:
                    print(f"ESP32: {response}")

            for key, _ in selector.select(timeout=0.02):
                device_index = key.data
                event = read_js_event(key.fileobj)
                if event is None:
                    continue

                _, value, event_type, number = event
                if event_type & JS_EVENT_INIT:
                    continue

                if event_type & JS_EVENT_AXIS:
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
                    elif control_mode == "ARM" and number in (0, 1):
                        if number == 0:
                            axis_states[(device_index, number)] = direction
                            last_axis_repeat[(device_index, number)] = now
                            if direction < 0:
                                send_drive("DRIVE_L")
                            elif direction > 0:
                                send_drive("DRIVE_R")
                            else:
                                send_drive("STOP")
                        elif direction == 0:
                            send_drive("STOP")

                elif event_type & JS_EVENT_BUTTON:
                    if number == 8 and value:
                        control_mode = toggle_control_mode(control_mode)
                        send_drive("STOP")
                        wheel_throttle.clear()
                        wheel_steering.clear()
                        axis_states.clear()
                        arm_button_states.clear()
                        print(f"Steuerungsmodus: {control_mode}")
                        print("Modus: FAHREN" if control_mode == "DRIVE" else "Modus: ARM-MOTOREN")
                    elif control_mode == "ARM" and number in (0, 1, 2, 3, 4, 5, 6, 7):
                        key = (device_index, number)
                        if value:
                            arm_button_states[key] = 1
                            arm_button_repeat[key] = now
                            if number == 0:
                                send("M 0 25")
                            elif number == 2:
                                send("M 0 110")
                            elif number == 1:
                                move_arm_motor(1, -1)
                            elif number == 3:
                                move_arm_motor(1, 1)
                            elif number == 4:
                                move_arm_motor(4, 1)
                            elif number == 6:
                                move_arm_motor(4, -1)
                            elif number == 5:
                                move_arm_motor(2, 1)
                            elif number == 7:
                                move_arm_motor(2, -1)
                        else:
                            arm_button_states.pop(key, None)
                            arm_button_repeat.pop(key, None)

            for (device_index, axis), direction in list(axis_states.items()):
                if now - last_axis_repeat[(device_index, axis)] >= repeat_interval:
                    if control_mode == "DRIVE" and axis in (0, 1):
                        send_drive(build_drive_command(
                            wheel_throttle.get(device_index, 0),
                            wheel_steering.get(device_index, 0),
                        ), repeat=True)
                    elif control_mode == "ARM" and axis == 0 and direction:
                        send_drive("DRIVE_L" if direction < 0 else "DRIVE_R", repeat=True)
                    last_axis_repeat[(device_index, axis)] = now

            for (device_index, button), _ in list(arm_button_states.items()):
                if control_mode != "ARM":
                    continue
                if now - arm_button_repeat[(device_index, button)] >= repeat_interval:
                    if button == 0:
                        send("M 0 25")
                    elif button == 2:
                        send("M 0 110")
                    elif button == 1:
                        move_arm_motor(1, -1)
                    elif button == 3:
                        move_arm_motor(1, 1)
                    elif button == 4:
                        move_arm_motor(4, 1)
                    elif button == 6:
                        move_arm_motor(4, -1)
                    elif button == 5:
                        move_arm_motor(2, 1)
                    elif button == 7:
                        move_arm_motor(2, -1)
                    arm_button_repeat[(device_index, button)] = now

    except KeyboardInterrupt:
        print("\nEinzelmotor-Steuerung beendet")
    finally:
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

    try:
        run_controller(devices, args.port, args.baudrate, args.repeat)
    except serial.SerialException as exc:
        print("Serial-Port konnte nicht geöffnet werden:", args.port)
        print("Fehler:", exc)
        sys.exit(1)


if __name__ == "__main__":
    main()
