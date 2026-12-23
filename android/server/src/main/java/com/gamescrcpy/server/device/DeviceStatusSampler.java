package com.gamescrcpy.server.device;

import android.os.BatteryManager;
import com.gamescrcpy.protocol.Messages.DeviceStatus;
import com.gamescrcpy.protocol.Messages.PhoneVolume;
import com.gamescrcpy.server.Log;
import com.gamescrcpy.server.ThreadPriority;
import java.io.BufferedReader;
import java.io.FileReader;
import java.io.IOException;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.ScheduledFuture;
import java.util.concurrent.TimeUnit;

public final class DeviceStatusSampler implements AutoCloseable {

    public interface Battery {
        BatteryReading read();
    }

    public interface CpuTimes {
        String read() throws IOException;
    }

    public interface Volume {
        int readPercent();
    }

    public interface Sink {
        void send(DeviceStatus status);

        default void sendVolume(PhoneVolume volume) {
        }
    }

    public record BatteryReading(boolean present, int level, int scale, int status, int plugged, int temperature) {
    }

    public record CpuSample(long total, long idle) {
    }

    private static final String PROC_STAT = "/proc/stat";
    private static final int CPU_FIELDS = 8;
    private static final int IDLE_FIELD = 3;
    private static final int IOWAIT_FIELD = 4;
    private static final int LEAST_CPU_FIELDS = 4;

    private final Battery battery;
    private final CpuTimes cpu;
    private final Volume volume;
    private final Sink sink;
    private final ScheduledExecutorService timer = Executors.newSingleThreadScheduledExecutor(task -> {
        final Thread thread = new Thread(ThreadPriority.atDefault(task), "gs-status");
        thread.setDaemon(true);
        return thread;
    });
    private ScheduledFuture<?> running;
    private int periodMs;
    private long generation;
    private CpuSample previous;
    private int lastVolume = -1;
    private boolean cpuWarned;

    public DeviceStatusSampler(Battery battery, CpuTimes cpu, Volume volume, Sink sink) {
        this.battery = battery;
        this.cpu = cpu;
        this.volume = volume;
        this.sink = sink;
    }

    public synchronized void subscribe(boolean on, int newPeriodMs) {
        if (!on) {
            stop();
            return;
        }
        if (running != null && newPeriodMs == periodMs) {
            return;
        }
        final long firstDelay = running != null ? newPeriodMs : 0;
        if (running != null) {
            running.cancel(false);
        } else {
            previous = null;
        }
        // The first report of a new subscription carries the volume even when it did not change
        // since the last subscription.
        lastVolume = -1;
        final long scheduled = ++generation;
        periodMs = newPeriodMs;
        try {
            running = timer.scheduleWithFixedDelay(() -> report(scheduled), firstDelay, newPeriodMs,
                    TimeUnit.MILLISECONDS);
        } catch (RejectedExecutionException e) {
            running = null;
            Log.w("the phone's status cannot be sampled any more", e);
        }
    }

    public synchronized void stop() {
        ++generation;
        if (running != null) {
            running.cancel(false);
            running = null;
        }
        previous = null;
        lastVolume = -1;
    }

    @Override
    public void close() {
        stop();
        timer.shutdownNow();
    }

    synchronized DeviceStatus sample() {
        final DeviceStatus status = new DeviceStatus();
        final BatteryReading reading = battery.read();
        if (reading != null && reading.present()) {
            status.batteryPercent = batteryPercent(reading.level(), reading.scale());
            status.charging = charging(reading.status(), reading.plugged());
            status.temperatureDeciC = temperatureDeciC(reading.temperature());
        }
        final CpuSample current = cpuSample();
        status.cpuPermille = cpuPermille(previous, current);
        previous = current;
        return status;
    }

    public static int batteryPercent(int level, int scale) {
        if (level < 0 || scale <= 0) {
            return DeviceStatus.UNKNOWN_BATTERY;
        }
        return (int) Math.min(DeviceStatus.MAX_BATTERY, (level * 100L + scale / 2) / scale);
    }

    public static boolean charging(int status, int plugged) {
        return status == BatteryManager.BATTERY_STATUS_CHARGING
                || (status == BatteryManager.BATTERY_STATUS_FULL && plugged != 0);
    }

    public static int temperatureDeciC(int temperature) {
        if (temperature <= Short.MIN_VALUE || temperature > Short.MAX_VALUE) {
            return DeviceStatus.UNKNOWN_TEMPERATURE;
        }
        return temperature;
    }

    public static CpuSample parseCpu(String text) {
        if (text == null) {
            return null;
        }
        final int end = text.indexOf('\n');
        final String[] fields = (end >= 0 ? text.substring(0, end) : text).trim().split("\\s+");
        if (fields.length < 1 + LEAST_CPU_FIELDS || !fields[0].equals("cpu")) {
            return null;
        }
        final int counted = Math.min(fields.length - 1, CPU_FIELDS);
        long total = 0;
        long idle = 0;
        try {
            for (int i = 0; i < counted; ++i) {
                final long value = Long.parseLong(fields[i + 1]);
                if (value < 0) {
                    return null;
                }
                total += value;
                if (i == IDLE_FIELD || i == IOWAIT_FIELD) {
                    idle += value;
                }
            }
        } catch (NumberFormatException e) {
            return null;
        }
        return new CpuSample(total, idle);
    }

    public static int cpuPermille(CpuSample before, CpuSample after) {
        if (before == null || after == null) {
            return DeviceStatus.UNKNOWN_CPU;
        }
        final long total = after.total() - before.total();
        final long idle = after.idle() - before.idle();
        if (total <= 0 || idle < 0) {
            return DeviceStatus.UNKNOWN_CPU;
        }
        final long busy = Math.max(0, total - idle);
        return (int) ((busy * DeviceStatus.MAX_CPU + total / 2) / total);
    }

    public static String readProcStat() throws IOException {
        try (BufferedReader reader = new BufferedReader(new FileReader(PROC_STAT))) {
            final String line = reader.readLine();
            if (line == null) {
                throw new IOException(PROC_STAT + " is empty");
            }
            return line;
        }
    }

    // The volume to report right now, or -1 when it cannot be read or did not change since the
    // last report. Held on the sampler rather than in the sink so a phone-side change of volume
    // goes out once, however often the status is sampled.
    synchronized int pollVolume() {
        final int percent = volume == null ? -1 : volume.readPercent();
        if (percent < 0 || percent == lastVolume) {
            return -1;
        }
        lastVolume = percent;
        return percent;
    }

    private void report(long scheduled) {
        try {
            final DeviceStatus status;
            final int percent;
            synchronized (this) {
                if (scheduled != generation) {
                    return;
                }
                status = sample();
                percent = pollVolume();
            }
            sink.send(status);
            if (percent >= 0) {
                final PhoneVolume report = new PhoneVolume();
                report.volumePercent = percent;
                sink.sendVolume(report);
            }
        } catch (RuntimeException e) {
            Log.w("cannot report the phone's status", e);
        }
    }

    private CpuSample cpuSample() {
        try {
            final CpuSample sample = parseCpu(cpu.read());
            if (sample == null) {
                warnCpu("the CPU use cannot be read: " + PROC_STAT + " has an unexpected first line", null);
            }
            return sample;
        } catch (IOException | RuntimeException e) {
            warnCpu("the CPU use cannot be read from " + PROC_STAT, e);
            return null;
        }
    }

    private void warnCpu(String message, Exception cause) {
        if (cpuWarned) {
            return;
        }
        cpuWarned = true;
        if (cause == null) {
            Log.w(message);
        } else {
            Log.w(message, cause);
        }
    }
}
