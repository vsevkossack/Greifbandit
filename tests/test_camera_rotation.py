import cv2
import numpy as np

from vision import camera_viewer, usb_camera_monitor

camera_viewer.cv2 = cv2


def test_camera_viewer_rotates_and_horizontally_flips_frame():
    frame = np.arange(18, dtype=np.uint8).reshape(2, 3, 3)

    expected = cv2.flip(
        cv2.rotate(frame, cv2.ROTATE_90_CLOCKWISE),
        1,
    )
    np.testing.assert_array_equal(camera_viewer.prepare_frame_for_display(frame), expected)


def test_camera_viewer_draws_reticle_at_frame_center():
    frame = np.zeros((100, 100, 3), dtype=np.uint8)
    camera_viewer.draw_reticle(frame)

    assert tuple(frame[50, 50]) == (0, 255, 0)
    assert tuple(frame[50, 20]) == (0, 255, 0)
    assert tuple(frame[20, 50]) == (0, 255, 0)
    assert tuple(frame[45, 45]) == (0, 0, 0)


def test_camera_viewer_finds_largest_dark_object_center():
    frame = np.full((100, 100, 3), 255, dtype=np.uint8)
    cv2.rectangle(frame, (10, 10), (29, 29), (0, 0, 0), -1)
    cv2.rectangle(frame, (60, 60), (89, 89), (0, 0, 0), -1)

    assert camera_viewer.find_largest_dark_object_center(frame) == (74, 74)


def test_usb_camera_monitor_rotates_frame_clockwise():
    frame = np.arange(18, dtype=np.uint8).reshape(2, 3, 3)

    expected = cv2.rotate(frame, cv2.ROTATE_90_CLOCKWISE)
    np.testing.assert_array_equal(usb_camera_monitor.prepare_frame_for_display(frame), expected)
