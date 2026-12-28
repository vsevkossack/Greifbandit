import importlib.util
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MODULE_PATH = ROOT / "vision" / "roboarm_joystick.py"

spec = importlib.util.spec_from_file_location("roboarm_joystick", MODULE_PATH)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def test_normalize_axis_respects_deadzone():
    assert module.normalize_axis(0) == 0
    assert module.normalize_axis(1799) == 0
    assert module.normalize_axis(1800) == 1
    assert module.normalize_axis(-32767) == -1


def test_button_commands_cover_controller_actions():
    assert module.BUTTON_COMMANDS[0] == "GRIPPER_OPEN"
    assert module.BUTTON_COMMANDS[2] == "GRIPPER_CLOSE"
    assert module.BUTTON_COMMANDS[1] == "WRIST_NEGATIVE"
    assert module.BUTTON_COMMANDS[3] == "WRIST_POSITIVE"
    assert module.BUTTON_COMMANDS[4] == "SHOULDER_UP"
    assert module.BUTTON_COMMANDS[6] == "SHOULDER_DOWN"
    assert module.BUTTON_COMMANDS[5] == "ELBOW_UP"
    assert module.BUTTON_COMMANDS[7] == "ELBOW_DOWN"
    assert module.BUTTON_COMMANDS[8] == "MODE"
    assert module.BUTTON_COMMANDS[9] == "HOME"


def test_js_event_struct_size():
    assert module.JS_EVENT_SIZE == 8


def test_single_motor_commands():
    assert module.build_single_motor_command(0, 95) == "M 0 95"
    assert module.build_single_motor_command(3, 200) == "M 4 180"
    assert module.build_single_motor_command(4, 120) == "M 5 120"
    assert module.build_single_motor_command(4, -1) == "M 5 0"


def test_motor_selection_wraps():
    assert module.select_next_servo(4, 1) == 0
    assert module.select_next_servo(0, -1) == 4


def test_motor_names_and_limits():
    assert len(module.SERVO_NAMES) == 5
    assert len(module.SERVO_PHYSICAL_INDEXES) == 5
    assert module.SERVO_PHYSICAL_INDEXES == [0, 1, 2, 4, 5]


def test_axis_1_builds_wheel_commands():
    assert module.build_drive_command(-1) == "DRIVE_F"
    assert module.build_drive_command(1) == "DRIVE_B"
    assert module.build_drive_command(0) == "STOP"


def test_drive_command_suppresses_repeated_stop():
    assert module.should_send_drive_command(None, "STOP") is True
    assert module.should_send_drive_command("STOP", "STOP") is False


def test_drive_command_repeats_movement_but_not_stop():
    assert module.should_send_drive_command("DRIVE_F", "DRIVE_F", repeat=True) is True
    assert module.should_send_drive_command("STOP", "STOP", repeat=True) is False


def test_axes_0_and_1_build_wheel_commands():
    assert module.build_drive_command(-1, 0) == "DRIVE_F"
    assert module.build_drive_command(1, 0) == "DRIVE_B"
    assert module.build_drive_command(0, -1) == "DRIVE_L"
    assert module.build_drive_command(0, 1) == "DRIVE_R"
    assert module.build_drive_command(-1, -1) == "DRIVE_FL"
    assert module.build_drive_command(-1, 1) == "DRIVE_FR"
    assert module.build_drive_command(1, -1) == "DRIVE_BL"
    assert module.build_drive_command(1, 1) == "DRIVE_BR"
    assert module.build_drive_command(0, 0) == "STOP"


def test_control_mode_toggle_for_button_8():
    assert module.toggle_control_mode("DRIVE") == "ARM"
    assert module.toggle_control_mode("ARM") == "DRIVE"


def test_shoulder_axes_use_rotation_and_lift_servos():
    assert module.build_shoulder_axis_command(0, 95) == "M 5 95"
    assert module.build_shoulder_axis_command(1, 120) == "M 4 120"


def test_physical_servo_limit_lookup():
    assert module.servo_limit_index(0) == 0
    assert module.servo_limit_index(5) == 4
