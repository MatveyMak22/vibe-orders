# iDevice Info — Build Instructions

Android app that reads iPhone device information via USB OTG using libimobiledevice.

## Architecture

```
┌────────────────────────────────────────┐
│           Android App (Kotlin)         │
│  ┌──────────┐  ┌────────────────────┐  │
│  │ UI/Button│  │ USB Host API       │  │
│  └────┬─────┘  │ - detect iPhone    │  │
│       │        │ - request perms    │  │
│       │        │ - get USB FD       │  │
│       │        └────────┬───────────┘  │
│       └──────┬──────────┘              │
│              │ JNI                     │
│  ┌───────────▼──────────────────────┐  │
│  │      Native Bridge (C)           │  │
│  │  ┌─────────────────────────┐     │  │
│  │  │  USB Transport          │     │  │
│  │  │  (ioctl USBDEVFS_BULK)  │     │  │
│  │  └───────────┬─────────────┘     │  │
│  │  ┌───────────▼─────────────┐     │  │
│  │  │  usbmux Protocol       │     │  │
│  │  │  (version + TCP over    │     │  │
│  │  │   USB handshake)        │     │  │
│  │  └───────────┬─────────────┘     │  │
│  │  ┌───────────▼─────────────┐     │  │
│  │  │  Lockdown Protocol /    │     │  │
│  │  │  libimobiledevice API   │     │  │
│  │  └─────────────────────────┘     │  │
│  └──────────────────────────────────┘  │
└────────────────────────────────────────┘
         │ USB OTG Cable
    ┌────▼────┐
    │  iPhone │
    └─────────┘
```

## Two Build Modes

### Mode 1: Direct Protocol (Default — No External Dependencies)

The app implements the lockdown protocol directly over USB, without needing
pre-compiled libimobiledevice libraries. This is the simplest way to build.

```bash
# Just open in Android Studio and build — no extra steps needed
```

### Mode 2: Full libimobiledevice (Requires Cross-Compilation)

Uses the complete libimobiledevice stack. Requires cross-compiling native
libraries for Android ARM64 first.

---

## Quick Start (Mode 1 — Direct)

### Prerequisites

- Android Studio (Hedgehog 2024.1+ recommended)
- Android SDK with API 35
- Android NDK 26+ (install via SDK Manager → SDK Tools → NDK)
- A real Android device with USB OTG support
- A USB OTG adapter/cable
- An iPhone

### Steps

1. **Open the project** in Android Studio:
   ```
   File → Open → select the android-idevice-info/ directory
   ```

2. **Sync Gradle** — Android Studio will download dependencies and set up NDK.

3. **Connect your Android device** via USB debugging.

4. **Build and run** (Shift+F10 or Run → Run 'app').

5. **Connect iPhone** to Android via USB OTG cable.

6. **Tap "Check Device"** in the app.

7. If prompted, accept "Trust this computer?" on the iPhone.

---

## Full Build (Mode 2 — libimobiledevice)

### Prerequisites

Everything from Mode 1, plus:
- Linux build machine (Ubuntu 22.04+ recommended)
- Build tools: `autoconf`, `automake`, `libtool`, `pkg-config`, `git`, `curl`

```bash
# Install build tools (Ubuntu/Debian)
sudo apt-get install -y autoconf automake libtool pkg-config git curl
```

### Step 1: Cross-Compile Dependencies

```bash
# Set your NDK path
export ANDROID_NDK_HOME=$HOME/Android/Sdk/ndk/26.1.10909125

# Run the cross-compilation script
cd android-idevice-info
./scripts/build-deps-android.sh
```

This builds and installs to `app/src/main/cpp/deps/`:
- OpenSSL 3.2.1
- libplist 2.6.0
- libimobiledevice-glue 1.3.0
- libusbmuxd 2.1.0
- libimobiledevice 1.3.0

### Step 2: Build Android App

Open in Android Studio and build normally. The `CMakeLists.txt` will
automatically detect the cross-compiled libraries and enable
`USE_LIBIMOBILEDEVICE`.

### Step 3: Verify .so Files in APK

The build system copies the `.so` files into `app/src/main/jniLibs/arm64-v8a/`.
You can verify they're packaged in the APK:

```bash
unzip -l app/build/outputs/apk/debug/app-debug.apk | grep '\.so'
```

---

## How USB Communication Works

### 1. Android USB Host API (Kotlin Layer)

The Android device must support USB Host mode (OTG). The app:

1. Scans connected USB devices for Apple vendor ID (`0x05AC`)
2. Finds the Apple usbmux interface (class=0xFF, subclass=0xFE, protocol=0x02)
3. Locates bulk IN and bulk OUT endpoints
4. Claims the interface via `UsbDeviceConnection`
5. Passes the file descriptor and endpoint addresses to native code via JNI

### 2. USB File Descriptor → Native Code

Android's `UsbDeviceConnection.getFileDescriptor()` returns a Linux file
descriptor. In native code, we use `ioctl(fd, USBDEVFS_BULK, &bulk)` to
perform bulk transfers — the same mechanism the Linux kernel uses for USB I/O.

```c
struct usbdevfs_bulktransfer bulk = {
    .ep = endpoint_address,    // e.g. 0x85 for IN, 0x04 for OUT
    .len = data_length,
    .timeout = 10000,          // ms
    .data = buffer
};
int ret = ioctl(usb_fd, USBDEVFS_BULK, &bulk);
```

### 3. USB Mux Protocol

iPhones use a multiplexing protocol over USB bulk transfers:

- **Version Exchange**: First packet exchanges protocol version (v2.0)
- **TCP over USB**: A mini TCP implementation with SYN/ACK handshake
- **Port 62078**: The lockdown service port on the iPhone

### 4. Lockdown Protocol

The lockdown service uses length-prefixed plist XML messages:

```
[4 bytes big-endian length][plist XML payload]
```

Key requests:
- `QueryType` → confirms lockdown service
- `GetValue` → retrieves device properties (ProductType, SerialNumber, etc.)

### 5. usbmuxd Proxy (Mode 2 only)

When using libimobiledevice, an in-process TCP server acts as a usbmuxd
replacement. It:

1. Listens on a random localhost port
2. Sets `USBMUXD_SOCKET_ADDRESS=127.0.0.1:<port>`
3. Handles `ListDevices`, `Connect`, `ReadBUID` messages from libusbmuxd
4. Translates them into USB bulk transfers

---

## AndroidManifest Permissions

```xml
<!-- USB Host mode (required) -->
<uses-feature android:name="android.hardware.usb.host" android:required="true" />
```

The device filter (`res/xml/device_filter.xml`) auto-launches the app when
an Apple device is connected:

```xml
<usb-device vendor-id="1452" />  <!-- 0x05AC = Apple -->
```

---

## Troubleshooting

### "No iPhone found"
- Ensure your Android device supports USB OTG
- Try a different OTG cable/adapter
- Some Android devices need OTG enabled in settings
- Check that the iPhone is unlocked

### "Cannot find Apple usbmux interface"
- Unlock the iPhone and dismiss any popups
- Try disconnecting and reconnecting
- Check the debug output for available interfaces

### "USB handshake failed"
- The iPhone may not be in the right state
- Try disconnecting, waiting 5 seconds, and reconnecting
- Ensure no other app is using the USB device

### "Trust this computer?" not appearing
- Disconnect and reconnect the iPhone
- On iPhone: Settings → General → Transfer or Reset → Reset Location & Privacy
- Then reconnect — the trust dialog should appear

### Values showing "N/A"
- Some values (ActivationState, BatteryCycleCount) require a paired/trusted
  connection. Accept "Trust this computer?" on the iPhone first.
- BatteryCycleCount specifically requires the `com.apple.mobile.battery`
  domain, which needs pairing.

---

## Project Structure

```
android-idevice-info/
├── build.gradle.kts              # Root Gradle build
├── settings.gradle.kts           # Project settings
├── gradle.properties             # Gradle properties
├── BUILD_INSTRUCTIONS.md         # This file
├── scripts/
│   └── build-deps-android.sh     # Cross-compilation script
└── app/
    ├── build.gradle.kts          # App-level build (NDK config)
    └── src/main/
        ├── AndroidManifest.xml   # Permissions + USB intent filter
        ├── kotlin/com/ideviceinfo/app/
        │   ├── MainActivity.kt  # UI + USB Host API logic
        │   └── NativeBridge.kt  # JNI declarations
        ├── cpp/
        │   ├── CMakeLists.txt    # Native build config
        │   ├── native_bridge.c   # JNI entry point + lockdown protocol
        │   ├── usb_transport.c/h # USB bulk I/O via ioctl
        │   ├── android_usbmuxd.c/h # In-process usbmuxd proxy
        │   └── deps/             # Cross-compiled libs (after build)
        └── res/
            ├── layout/activity_main.xml
            ├── values/strings.xml
            ├── values/themes.xml
            └── xml/device_filter.xml
```

---

## Limitations (MVP)

- **ARM64 only** — x86/x86_64 not built (most real Android devices are ARM64)
- **No full pairing** — First-time trust is handled by iOS, but the pair
  record is not persisted. Some values may not be available without pairing.
- **Single device** — Only handles one iPhone at a time
- **No SSL/TLS** — The lockdown SSL handshake (needed for paired sessions)
  is not implemented in direct mode. Use libimobiledevice mode for full support.
- **Basic error handling** — Errors are reported as JSON but not all edge
  cases are covered.
