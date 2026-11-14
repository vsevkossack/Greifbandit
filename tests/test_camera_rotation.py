import cv2
import numpy as np

from vision import camera_viewer, usb_camera_monitor


def test_camera_viewer_rotates_frame_clockwise():
    frame = np.arange(18, dtype=np.uint8).reshape(2, 3, 3)

    expected = cv2.rotate(frame, cv2.ROTATE_90_CLOCKWISE)
    np.testing.assert_array_equal(camera_viewer.prepare_frame_for_display(frame), expected)


def test_usb_camera_monitor_rotates_frame_clockwise():
    frame = np.arange(18, dtype=np.uint8).reshape(2, 3, 3)

    expected = cv2.rotate(frame, cv2.ROTATE_90_CLOCKWISE)
    np.testing.assert_array_equal(usb_camera_monitor.prepare_frame_for_display(frame), expected)
