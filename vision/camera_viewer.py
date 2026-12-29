import argparse
import socket
import sys
import time
import urllib.parse
import urllib.request

cv2 = None


def prepare_frame_for_display(frame):
    if frame is None:
        return None
    rotated = cv2.rotate(frame, cv2.ROTATE_90_CLOCKWISE)
    return cv2.flip(rotated, 1)


def draw_reticle(frame):
    if frame is None:
        return None

    height, width = frame.shape[:2]
    center_x = width // 2
    center_y = height // 2
    color = (0, 255, 0)
    line_length = 30
    circle_radius = 12

    cv2.line(frame, (center_x - line_length, center_y), (center_x + line_length, center_y), color, 2)
    cv2.line(frame, (center_x, center_y - line_length), (center_x, center_y + line_length), color, 2)
    cv2.circle(frame, (center_x, center_y), circle_radius, color, 2)
    return frame


def find_largest_dark_object_center(frame):
    if frame is None:
        return None

    gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
    _, dark_mask = cv2.threshold(
        gray,
        0,
        255,
        cv2.THRESH_BINARY_INV + cv2.THRESH_OTSU,
    )

    component_count, labels, stats, centroids = cv2.connectedComponentsWithStats(
        dark_mask,
        connectivity=8,
    )
    if component_count <= 1:
        return None

    component_areas = stats[1:, cv2.CC_STAT_AREA]
    largest_component = int(component_areas.argmax()) + 1
    if component_areas[largest_component - 1] < 25:
        return None

    center_x, center_y = centroids[largest_component]
    return int(round(center_x)), int(round(center_y))


def draw_floating_reticle(frame, center):
    if frame is None or center is None:
        return frame

    center_x, center_y = center
    color = (0, 0, 255)
    line_length = 18
    circle_radius = 8

    cv2.line(frame, (center_x - line_length, center_y), (center_x + line_length, center_y), color, 2)
    cv2.line(frame, (center_x, center_y - line_length), (center_x, center_y + line_length), color, 2)
    cv2.circle(frame, (center_x, center_y), circle_radius, color, 2)
    return frame


def check_camera_connection(url, quiet=False):
    parsed_url = urllib.parse.urlparse(url)
    host = parsed_url.hostname
    if not host:
        print(f"Invalid camera URL: {url}")
        return False

    port = parsed_url.port or (443 if parsed_url.scheme == "https" else 80)
    try:
        with socket.create_connection((host, port), timeout=2.0):
            return True
    except OSError as exc:
        if host == "192.168.4.1" and not quiet:
            print(
                "Camera Wi-Fi is not connected to this computer.\n"
                "Connect the computer to the camera Wi-Fi network "
                "(usually 192.168.4.x), then run the viewer again."
            )
        elif not quiet:
            print(f"Camera is unavailable at {host}:{port}: {exc}")
        return False


def main():
    global cv2

    parser = argparse.ArgumentParser(description="Greifbandit ESP32 camera viewer")
    parser.add_argument("--url", default="http://192.168.4", help="URL to the camera stream")
    parser.add_argument("--window", default="Greifbandit Camera", help="Window title")
    args = parser.parse_args()

    try:
        if check_camera_connection(args.url, quiet=True):
            print("Camera connected. Starting viewer...")
        else:
            print("Waiting for camera Wi-Fi...")
            print(
                "Camera Wi-Fi is not connected to this computer.\n"
                "Connect the computer to the camera Wi-Fi network "
                "(usually 192.168.4.x), then the viewer will continue automatically."
            )
            while not check_camera_connection(args.url, quiet=True):
                time.sleep(2.0)
            print("Camera connected. Starting viewer...")
    except KeyboardInterrupt:
        print("\nStopped while waiting for the camera.")
        return 0

    try:
        import numpy as np
    except ImportError:
        print("Missing Python dependency 'numpy'. Install it with: python3 -m pip install numpy")
        return 1

    try:
        import cv2 as cv2_module
    except ImportError:
        print(
            "Missing Python dependency 'cv2' (OpenCV).\n"
            "Install it with: python3 -m pip install opencv-python"
        )
        return 1

    cv2 = cv2_module

    print("Connecting to:", args.url)
    print("Press 'q' to quit, 's' to save snapshot.")

    # Створюємо вікно OpenCV
    cv2.namedWindow(args.window, cv2.WINDOW_AUTOSIZE)

    # Лічильник для розрахунку реальних FPS
    last_time = time.time()
    frame_count = 0
    frame = None
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    while True:
        try:
            # Робимо швидкий одиночний запит до плати
            req = urllib.request.Request(args.url, headers={"User-Agent": "GreifbanditCam/1.0"})
            with opener.open(req, timeout=2.0) as response:
                # Читаємо весь отриманий JPEG-файл у пам'ять
                img_bytes = response.read()
                
                if not img_bytes:
                    continue
                
                # Декодуємо байтовий масив у картинку OpenCV
                arr = np.frombuffer(img_bytes, dtype=np.uint8)
                frame = cv2.imdecode(arr, cv2.IMREAD_COLOR)
                
                if frame is not None:
                    frame = prepare_frame_for_display(frame)
                    dark_object_center = find_largest_dark_object_center(frame)
                    frame = draw_reticle(frame)
                    frame = draw_floating_reticle(frame, dark_object_center)
                    # Виводимо картинку у вікно
                    cv2.imshow(args.window, frame)
                    
                    # Рахуємо FPS для діагностики
                    frame_count += 1
                    if time.time() - last_time >= 1.0:
                        print(f"Diagnostics: Streaming at {frame_count} FPS", flush=True)
                        frame_count = 0
                        last_time = time.time()

        except Exception as exc:
            # Виводимо помилку підключення, якщо плата не відповіла
            print(f"Network diagnostic: {exc}", flush=True)
            time.sleep(0.5) # Пауза перед наступною спробою, щоб не заспамити мережу
            continue

        # Обробка кнопок (чекаємо 1 мілісекунду)
        key = cv2.waitKey(1) & 0xFF
        if key == ord('q'):
            print("Quitting...")
            break
        if key == ord('s'):
            if frame is None:
                print("No frame available to save.")
                continue
            filename = time.strftime("greifbandit_%Y%m%d_%H%M%S.jpg")
            cv2.imwrite(filename, frame)
            print("Saved snapshot:", filename)

    cv2.destroyAllWindows()
    return 0

if __name__ == "__main__":
    sys.exit(main())
