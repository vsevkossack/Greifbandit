import importlib.util
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MODULE_PATH = ROOT / "vision" / "roboarm_keyboard.py"

spec = importlib.util.spec_from_file_location("roboarm_keyboard", MODULE_PATH)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def test_should_stop_after_inactivity():
    active_keys = {"W": 0.0}

    assert module.should_stop_after_inactivity(
        active_keys,
        last_input_time=0.0,
        now=0.3,
        release_timeout=0.12,
    )
    assert active_keys == {}


def test_should_not_stop_while_key_is_still_active():
    active_keys = {"W": 0.0}

    assert not module.should_stop_after_inactivity(
        active_keys,
        last_input_time=0.05,
        now=0.08,
        release_timeout=0.12,
    )
    assert active_keys == {"W": 0.0}


def test_should_map_arrow_keys_and_grab_alias():
    assert module.key_to_command(module.curses.KEY_UP) == "UP"
    assert module.key_to_command(module.curses.KEY_DOWN) == "DOWN"
    assert module.key_to_command(module.curses.KEY_LEFT) == "LEFT"
    assert module.key_to_command(module.curses.KEY_RIGHT) == "RIGHT"
    assert module.key_to_command(ord("G")) == "G"
    assert module.key_to_command(ord("g")) == "G"


def test_uppercase_q_quits_lowercase_q_is_not_a_command():
    assert module.is_quit_key(ord("Q"))
    assert not module.is_quit_key(ord("q"))
    assert module.key_to_command(ord("q")) is None


def test_creative_mode_xyz_controls():
    assert module.key_to_command(ord("W")) == "UP"
    assert module.key_to_command(ord("S")) == "DOWN"
    assert module.key_to_command(ord("A")) == "LEFT"
    assert module.key_to_command(ord("D")) == "RIGHT"
    assert module.key_to_command(ord(" ")) == "SPACE"
    assert module.key_to_command(module.curses.KEY_SLEFT) in {"SHIFT", None}
