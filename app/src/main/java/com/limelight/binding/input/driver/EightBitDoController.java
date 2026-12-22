package com.limelight.binding.input.driver;

import android.hardware.usb.UsbConstants;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbEndpoint;
import android.hardware.usb.UsbInterface;
import android.os.SystemClock;

import com.limelight.LimeLog;
import com.limelight.nvstream.input.ControllerPacket;
import com.limelight.nvstream.jni.MoonBridge;

/**
 * 8BitDo Ultimate 2 Wireless through its 2.4G adapter, as it appears to Android (2dc8:6012, a
 * HID gamepad). Its reports are checked first: if they aren't in this layout it goes back to
 * Android at once (working there, without rumble) and isn't taken again until plugged in again. Android reads its buttons but has no way to rumble it, so during a stream
 * TunaReceive takes the adapter over and reads and rumbles it itself.
 *
 * Report layout and rumble command follow SDL's HIDAPI 8BitDo driver (SDL_hidapi_8bitdo.c):
 * input report 0x03 or 0x04 with the hat at byte 1, sticks at 2-5 (centre 0x7f), right then
 * left trigger at 6-7, buttons at 8-10; rumble is output report 0x05 {low, high, 0, 0}.
 * Rumble needs controller firmware 1.03 or later, which sends 34-byte reports (1.02 sent 12).
 */
public class EightBitDoController extends AbstractController {
    private static final int VENDOR_8BITDO = 0x2dc8;
    private static final int PRODUCT_ULTIMATE2_WIRELESS = 0x6012;
    /**
     * 2dc8:6013 is an 8BitDo 2.4G adapter with no controller connected (off, or not paired with
     * it): not a controller, never taken.
     */
    private static final int ADAPTER_WAITING = 0x6013;

    public static boolean isWaitingAdapter(UsbDevice device) {
        return device.getVendorId() == VENDOR_8BITDO && device.getProductId() == ADAPTER_WAITING;
    }

    /** The 8BitDo controllers taken this way. */
    public static boolean isOurProduct(int vendorId, int productId) {
        return vendorId == VENDOR_8BITDO && productId == PRODUCT_ULTIMATE2_WIRELESS;
    }

    /** Devices whose reports weren't in this layout: left to Android until plugged in again. */
    public static final java.util.Set<String> rejected = java.util.Collections.synchronizedSet(new java.util.HashSet<>());

    /** A device that's plugged in again is given another chance. */
    public static void forget(String deviceName) {
        rejected.remove(deviceName);
    }
    private static final int FIRMWARE_WITH_RUMBLE_REPORT_SIZE = 34;

    /** Size of the last input report seen, for Check my controller (0 = not seen yet). */
    public static volatile int lastReportSize;
    /** Battery from the last report: percent, or -1 if unknown; and whether it's charging. */
    public static volatile int batteryPercent = -1;
    public static volatile boolean batteryCharging;
    /** When the battery was last read (uptime ms), so a controller that has gone isn't shown. */
    public static volatile long batteryReadMs;

    private static final float STANDARD_GRAVITY = 9.80665f;
    private static final long MOTION_EVERY_MS = 5;  // 200 a second is plenty for games
    private static final int LOW_BATTERY_PCT = 15;

    private final UsbDriverListener ownListener;
    private long lastMotionMs;
    private boolean lowBatteryWarned;
    private long batterySentMs;
    private int batterySends;
    private int lastSentLevel = -1;
    private boolean lastSentCharging;
    private static final long BATTERY_RESEND_MS = 60_000;
    // Last state sent, so unchanged reports (it sends up to 1000 a second) aren't passed on
    private int sentButtons = -1;
    private float sentLX, sentLY, sentRX, sentRY, sentLT, sentRT;

    private final UsbDevice device;
    private final UsbDeviceConnection connection;
    private UsbInterface iface;
    private UsbEndpoint inEndpt, outEndpt;
    private Thread inputThread;
    private volatile boolean stopped;
    private volatile boolean rumbleSupported;

    // Rumble goes out from its own thread: the latest strength always wins, and a rumble that
    // is still on is sent again regularly, so a missed report or a controller that lets a long
    // rumble lapse doesn't leave it silent
    private static final long RUMBLE_REFRESH_MS = 200;
    private final Object rumbleLock = new Object();
    private short wantLow, wantHigh;
    private boolean rumbleChanged;
    private Thread rumbleThread;

    public static boolean canClaimDevice(UsbDevice device) {
        return isOurProduct(device.getVendorId(), device.getProductId()) &&
                !rejected.contains(device.getDeviceName()) &&
                device.getInterfaceCount() >= 1 &&
                device.getInterface(0).getInterfaceClass() == UsbConstants.USB_CLASS_HID;
    }

    public EightBitDoController(UsbDevice device, UsbDeviceConnection connection, int deviceId, UsbDriverListener listener) {
        super(deviceId, listener, device.getVendorId(), device.getProductId());
        this.device = device;
        this.connection = connection;
        this.type = MoonBridge.LI_CTYPE_XBOX;
        this.ownListener = listener;
        this.capabilities = (short) (MoonBridge.LI_CCAP_ANALOG_TRIGGERS | MoonBridge.LI_CCAP_RUMBLE |
                MoonBridge.LI_CCAP_GYRO | MoonBridge.LI_CCAP_ACCEL);
        this.supportedButtonFlags =
                ControllerPacket.A_FLAG | ControllerPacket.B_FLAG | ControllerPacket.X_FLAG | ControllerPacket.Y_FLAG |
                ControllerPacket.UP_FLAG | ControllerPacket.DOWN_FLAG | ControllerPacket.LEFT_FLAG | ControllerPacket.RIGHT_FLAG |
                ControllerPacket.LB_FLAG | ControllerPacket.RB_FLAG |
                ControllerPacket.LS_CLK_FLAG | ControllerPacket.RS_CLK_FLAG |
                ControllerPacket.BACK_FLAG | ControllerPacket.PLAY_FLAG | ControllerPacket.SPECIAL_BUTTON_FLAG |
                ControllerPacket.PADDLE1_FLAG | ControllerPacket.PADDLE2_FLAG |
                ControllerPacket.PADDLE3_FLAG | ControllerPacket.PADDLE4_FLAG | ControllerPacket.MISC_FLAG;
    }

    /** How many adapters TunaReceive is driving right now (AdapterDoctor leaves those alone). */
    public static final java.util.concurrent.atomic.AtomicInteger active = new java.util.concurrent.atomic.AtomicInteger();

    /** Whether Android has any of these controllers as its own input device (its driver is on it). */
    public static boolean androidHasIt() {
        return androidHasIt(PRODUCT_ULTIMATE2_WIRELESS);
    }

    /** Whether Android has this model as its own input device (each model on its own, as two can be plugged in). */
    public static boolean androidHasIt(int productId) {
        for (int id : android.view.InputDevice.getDeviceIds()) {
            android.view.InputDevice dev = android.view.InputDevice.getDevice(id);
            if (dev != null && dev.getVendorId() == VENDOR_8BITDO && dev.getProductId() == productId) {
                return true;
            }
        }
        return false;
    }

    /**
     * Gives the adapter back to Android's own driver after TunaReceive let go of it, then checks
     * Android really has it again; if not, the adapter is reset so Android sets it up from scratch.
     * Closes the connection when done (on its own thread: it waits a moment for Android).
     */
    public static void giveBack(final UsbDeviceConnection connection, final int ifaceId) {
        giveBack(connection, ifaceId, PRODUCT_ULTIMATE2_WIRELESS);
    }

    public static void giveBack(final UsbDeviceConnection connection, final int ifaceId, final int productId) {
        boolean connected = false;
        try {
            connected = com.limelight.nvstream.jni.MoonBridge.reconnectUsbKernelDriver(connection.getFileDescriptor(), ifaceId);
        } catch (Throwable t) {
            LimeLog.warning("8BitDo: couldn't ask for Android's driver: " + t);
        }
        LimeLog.info("8BitDo: Android's driver asked back" + (connected ? "" : " (refused)"));
        final boolean asked = connected;
        new Thread(() -> {
            try {
                long until = SystemClock.uptimeMillis() + 2500;
                while (asked && !androidHasIt(productId) && SystemClock.uptimeMillis() < until) {
                    Thread.sleep(250);
                }
                // (Only the Ultimate 2 Wireless: Android runs it, and a reset brings it back. The
                // Ultimate 2 isn't made a controller by Android at all; TunaHome runs it instead,
                // so there's nothing to bring back)
                if (productId == PRODUCT_ULTIMATE2_WIRELESS && !androidHasIt(productId)) {
                    boolean reset = false;
                    try {
                        reset = com.limelight.nvstream.jni.MoonBridge.resetUsbDevice(connection.getFileDescriptor());
                    } catch (Throwable t) {
                        LimeLog.warning("8BitDo: reset failed: " + t);
                    }
                    LimeLog.warning("8BitDo: Android didn't take the adapter back; " + (reset ? "reset it" : "reset refused"));
                } else {
                    LimeLog.info("8BitDo: Android has the adapter again");
                }
            } catch (InterruptedException ignored) {
            } finally {
                connection.close();
            }
        }, "8BitDo give back").start();
    }

    @Override
    public boolean start() {
        iface = device.getInterface(0);
        // Takes the gamepad away from Android's own HID driver, which can't rumble it
        if (!connection.claimInterface(iface, true)) {
            LimeLog.warning("8BitDo: couldn't take over the adapter");
            return false;
        }
        for (int i = 0; i < iface.getEndpointCount(); i++) {
            UsbEndpoint endpt = iface.getEndpoint(i);
            if (endpt.getType() != UsbConstants.USB_ENDPOINT_XFER_INT) {
                continue;
            }
            if (endpt.getDirection() == UsbConstants.USB_DIR_IN && inEndpt == null) {
                inEndpt = endpt;
            } else if (endpt.getDirection() == UsbConstants.USB_DIR_OUT && outEndpt == null) {
                outEndpt = endpt;
            }
        }
        if (inEndpt == null) {
            LimeLog.warning("8BitDo: no input endpoint");
            connection.releaseInterface(iface);
            // Not ours after all: Android's driver goes back on (the caller closes the connection)
            try {
                com.limelight.nvstream.jni.MoonBridge.reattachUsbKernelDriver(connection.getFileDescriptor(), iface.getId());
            } catch (Throwable t) {
                LimeLog.warning("8BitDo: couldn't give the adapter back to Android: " + t);
            }
            return false;
        }
        active.incrementAndGet();

        inputThread = new Thread(this::readLoop, "8BitDo input");
        inputThread.start();
        rumbleThread = new Thread(this::rumbleLoop, "8BitDo rumble");
        rumbleThread.start();
        return true;
    }

    private void readLoop() {
        try {
            // Let Android's own copy of the controller go away first, so this one gets its number
            Thread.sleep(1000);
        } catch (InterruptedException e) {
            return;
        }
        notifyDeviceAdded();

        byte[] buffer = new byte[64];
        // Reports in this layout must turn up: a model whose reports differ goes back to Android
        int reports = 0;
        long firstReportAt = 0;
        int reportSize = 0;
        boolean layoutOk = false;
        while (!stopped && !Thread.currentThread().isInterrupted()) {
            long started = SystemClock.uptimeMillis();
            int res = connection.bulkTransfer(inEndpt, buffer, buffer.length, 3000);
            if (res <= 0) {
                if (SystemClock.uptimeMillis() - started < 1000) {
                    // Failed straight away rather than timing out: the adapter has gone
                    LimeLog.warning("8BitDo: adapter stopped responding");
                    stop();
                    break;
                }
                continue;
            }
            // (this controller's own size: judged by the one kept for the check screen, only the
            // first controller of the first game would ever have been found to rumble)
            if (reportSize != res) {
                reportSize = res;
                lastReportSize = res;
                rumbleSupported = res >= FIRMWARE_WITH_RUMBLE_REPORT_SIZE;
                LimeLog.info("8BitDo: " + res + "-byte reports, rumble " +
                        (rumbleSupported ? "available" : "needs controller firmware 1.03 or later"));
            }
            if (!layoutOk) {
                reports++;
                if (reports == 1) {
                    firstReportAt = SystemClock.uptimeMillis();
                    LimeLog.info("8BitDo " + String.format("%04x", device.getProductId()) + ": first report " + hex(buffer, Math.min(res, 16)));
                }
                if (looksRight(buffer, res)) {
                    layoutOk = true;
                } else if (reports >= 40 && SystemClock.uptimeMillis() - firstReportAt > 5000) {
                    // (Five seconds of reports and not one in this layout: a stick held over
                    // when it starts can't cause this, one at rest is enough)
                    LimeLog.warning("8BitDo " + String.format("%04x", device.getProductId()) +
                            ": its reports aren't in the expected layout; giving it back to Android");
                    rejected.add(device.getDeviceName());
                    stop();
                    break;
                } else {
                    continue;
                }
            }
            if (parse(buffer, res)) {
                if (changedSinceSent()) {
                    reportInput();
                }
                parseMotionAndBattery(buffer, res);
            }
        }
    }

    private static String hex(byte[] b, int n) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < n; i++) {
            sb.append(String.format("%02x", b[i] & 0xff));
        }
        return sb.toString();
    }

    /**
     * A report in the layout this reads: its report ID, enough bytes, and the sticks near the
     * middle at rest (a controller at rest sends this first; a different layout almost never
     * has all four stick bytes within reach of 0x7f).
     */
    private static boolean looksRight(byte[] r, int size) {
        if (size < 10) {
            return false;
        }
        int id = r[0] & 0xff;
        if (id != 0x03 && id != 0x04 && id != 0x01) {
            return false;
        }
        int hat = r[1] & 0xff;
        if (hat > 0x0f) {
            return false;
        }
        for (int i = 2; i <= 5; i++) {
            int v = r[i] & 0xff;
            if (v < 0x40 || v > 0xc0) {
                return false;
            }
        }
        return true;
    }

    private boolean changedSinceSent() {
        if (buttonFlags == sentButtons && leftStickX == sentLX && leftStickY == sentLY &&
                rightStickX == sentRX && rightStickY == sentRY && leftTrigger == sentLT && rightTrigger == sentRT) {
            return false;
        }
        sentButtons = buttonFlags;
        sentLX = leftStickX;
        sentLY = leftStickY;
        sentRX = rightStickX;
        sentRY = rightStickY;
        sentLT = leftTrigger;
        sentRT = rightTrigger;
        return true;
    }

    private static short le16(byte[] r, int offset) {
        return (short) ((r[offset] & 0xff) | (r[offset + 1] << 8));
    }

    /**
     * Firmware 1.03+ reports also carry battery (byte 14) and motion (bytes 15-26), mapped to
     * the axes games expect as SDL does it: accel in m/s^2 (4096 per g), gyro in deg/s (±2000).
     */
    private void parseMotionAndBattery(byte[] r, int size) {
        if (size < 27) {
            return;
        }
        int battery = r[14] & 0xff;
        int level = battery & 0x7f;
        boolean charging = (battery & 0x80) != 0;
        if (level <= 100) {
            // Tell the PC when it changes, and again now and then in case a report went missing
            long nowMs = SystemClock.uptimeMillis();
            boolean changed = level != lastSentLevel || charging != lastSentCharging;
            long wait = changed ? 2_000 : (batterySends < 3 ? 3_000 : BATTERY_RESEND_MS);
            if (nowMs - batterySentMs > wait) {
                // The first few go out quickly: the PC ignores any sent before it has set up the controller
                batterySentMs = nowMs;
                batterySends++;
                lastSentLevel = level;
                lastSentCharging = charging;
                reportBattery(charging ? (level >= 100 ? MoonBridge.LI_BATTERY_STATE_FULL : MoonBridge.LI_BATTERY_STATE_CHARGING)
                                : MoonBridge.LI_BATTERY_STATE_DISCHARGING, (byte) level);
            }
            batteryPercent = level;
            batteryCharging = charging;
            batteryReadMs = nowMs;
            if (level <= LOW_BATTERY_PCT && !charging && !lowBatteryWarned) {
                lowBatteryWarned = true;
                warnLowBattery(level);
            } else if (charging || level > LOW_BATTERY_PCT + 5) {
                lowBatteryWarned = false;
            }
        }

        long now = SystemClock.uptimeMillis();
        if (now - lastMotionMs < MOTION_EVERY_MS) {
            return;
        }
        lastMotionMs = now;
        float accelScale = STANDARD_GRAVITY / 4096f;
        float gyroScale = 2000f / 32767f;
        accelX = -le16(r, 17) * accelScale;
        accelY = le16(r, 19) * accelScale;
        accelZ = -le16(r, 15) * accelScale;
        gyroX = -le16(r, 23) * gyroScale;
        gyroY = le16(r, 25) * gyroScale;
        gyroZ = -le16(r, 21) * gyroScale;
        reportMotion();
    }

    private void warnLowBattery(int level) {
        if (!(ownListener instanceof android.content.Context)) {
            return;
        }
        final android.content.Context context = (android.content.Context) ownListener;
        new android.os.Handler(android.os.Looper.getMainLooper()).post(() ->
                android.widget.Toast.makeText(context,
                        context.getString(com.limelight.R.string.controller_battery_low, level),
                        android.widget.Toast.LENGTH_LONG).show());
    }

    private static float stick(int raw) {
        float v = (raw - 127) / 127f;
        return Math.max(-1f, Math.min(1f, v));
    }

    private boolean parse(byte[] r, int size) {
        if (size < 10) {
            return false;
        }
        int id = r[0] & 0xff;
        if (id != 0x03 && id != 0x04 && id != 0x01) {
            return false;
        }

        // Hat: 0 is up, then clockwise in eighths; anything else is centred
        int hat = r[1] & 0xff;
        boolean up = hat == 0 || hat == 1 || hat == 7;
        boolean right = hat == 1 || hat == 2 || hat == 3;
        boolean down = hat == 3 || hat == 4 || hat == 5;
        boolean left = hat == 5 || hat == 6 || hat == 7;
        setButtonFlag(ControllerPacket.UP_FLAG, up ? 1 : 0);
        setButtonFlag(ControllerPacket.RIGHT_FLAG, right ? 1 : 0);
        setButtonFlag(ControllerPacket.DOWN_FLAG, down ? 1 : 0);
        setButtonFlag(ControllerPacket.LEFT_FLAG, left ? 1 : 0);

        // Sticks: centre 0x7f; positive Y is down, as the other drivers report it
        leftStickX = stick(r[2] & 0xff);
        leftStickY = stick(r[3] & 0xff);
        rightStickX = stick(r[4] & 0xff);
        rightStickY = stick(r[5] & 0xff);

        rightTrigger = (r[6] & 0xff) / 255f;
        leftTrigger = (r[7] & 0xff) / 255f;

        int b = r[8] & 0xff;
        setButtonFlag(ControllerPacket.A_FLAG, b & 0x01);
        setButtonFlag(ControllerPacket.B_FLAG, b & 0x02);
        setButtonFlag(ControllerPacket.X_FLAG, b & 0x08);
        setButtonFlag(ControllerPacket.Y_FLAG, b & 0x10);
        setButtonFlag(ControllerPacket.LB_FLAG, b & 0x40);
        setButtonFlag(ControllerPacket.RB_FLAG, b & 0x80);
        setButtonFlag(ControllerPacket.PADDLE1_FLAG, b & 0x20);
        setButtonFlag(ControllerPacket.PADDLE2_FLAG, b & 0x04);

        b = r[9] & 0xff;
        setButtonFlag(ControllerPacket.SPECIAL_BUTTON_FLAG, b & 0x10);
        setButtonFlag(ControllerPacket.BACK_FLAG, b & 0x04);
        setButtonFlag(ControllerPacket.PLAY_FLAG, b & 0x08);
        setButtonFlag(ControllerPacket.LS_CLK_FLAG, b & 0x20);
        setButtonFlag(ControllerPacket.RS_CLK_FLAG, b & 0x40);
        setButtonFlag(ControllerPacket.MISC_FLAG, b & 0x80);

        if (size > 10) {
            b = r[10] & 0xff;
            setButtonFlag(ControllerPacket.PADDLE3_FLAG, b & 0x01);
            setButtonFlag(ControllerPacket.PADDLE4_FLAG, b & 0x02);
        }
        return true;
    }

    @Override
    public void rumble(short lowFreqMotor, short highFreqMotor) {
        synchronized (rumbleLock) {
            wantLow = lowFreqMotor;
            wantHigh = highFreqMotor;
            rumbleChanged = true;
            rumbleLock.notifyAll();
        }
    }

    private void rumbleLoop() {
        long lastSent = 0;
        while (!stopped) {
            short low, high;
            boolean changed;
            synchronized (rumbleLock) {
                if (!rumbleChanged) {
                    try {
                        rumbleLock.wait(RUMBLE_REFRESH_MS);
                    } catch (InterruptedException e) {
                        break;
                    }
                }
                low = wantLow;
                high = wantHigh;
                changed = rumbleChanged;
                rumbleChanged = false;
            }
            long now = SystemClock.uptimeMillis();
            boolean on = low != 0 || high != 0;
            if (changed || (on && now - lastSent >= RUMBLE_REFRESH_MS)) {
                sendRumble(low, high);
                lastSent = now;
            }
        }
    }

    private void sendRumble(short lowFreqMotor, short highFreqMotor) {
        if (!rumbleSupported) {
            return;
        }
        byte[] report = {
                0x05,
                (byte) ((lowFreqMotor >> 8) & 0xff),
                (byte) ((highFreqMotor >> 8) & 0xff),
                0x00,
                0x00,
        };
        int res;
        if (outEndpt != null) {
            res = connection.bulkTransfer(outEndpt, report, report.length, 250);
        } else {
            // HID SET_REPORT (output report 5) on the control endpoint
            res = connection.controlTransfer(0x21, 0x09, (0x02 << 8) | 0x05, iface.getId(), report, report.length, 250);
        }
        if (res != report.length) {
            LimeLog.warning("8BitDo: rumble not sent (" + res + ")");
        }
    }

    @Override
    public void rumbleTriggers(short leftTrigger, short rightTrigger) {
        // This controller has no trigger motors
    }

    @Override
    public void stop() {
        if (stopped) {
            return;
        }
        stopped = true;
        if (rumbleThread != null) {
            rumbleThread.interrupt();
            rumbleThread = null;
        }
        // Stop any rumble before letting go
        sendRumble((short) 0, (short) 0);
        if (inputThread != null) {
            inputThread.interrupt();
            inputThread = null;
        }
        if (iface != null && inEndpt != null) {
            active.decrementAndGet();
            connection.releaseInterface(iface);
            // Give the adapter back to Android's own driver: letting go alone leaves it with
            // none, and the controller then works nowhere (not even TunaHome) until unplugged.
            // giveBack closes the connection once Android has it.
            giveBack(connection, iface.getId(), device.getProductId());
        } else {
            connection.close();
        }
        notifyDeviceRemoved();
    }
}
