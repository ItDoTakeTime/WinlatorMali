package com.winlator.cmod.perf;

import android.util.Log;

import com.winlator.cmod.core.ProcessHelper;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

/**
 * CPU Cluster topology detection and affinity manager.
 * Detects Prime / Big CPU cores by inspecting per-core max clock speeds from sysfs.
 */
public class CpuTopology {
    private static final String TAG = "CpuTopology";
    private static final ConcurrentHashMap<Integer, ConcurrentHashMap<Integer, Integer>> originalAffinityMasks = new ConcurrentHashMap<>();
    private static final ConcurrentHashMap<Integer, ConcurrentHashMap<Integer, Long>> originalAffinityStartTimes = new ConcurrentHashMap<>();

    public static List<Integer> detectBigCoreIndices() {
        return detectBigCoreIndices(0);
    }

    private static List<Integer> detectBigCoreIndices(int targetPid) {
        List<Integer> onlineCpus = readCpuList("/sys/devices/system/cpu/online");
        List<Integer> allowedCpus = readAllowedCpuList(targetPid);
        List<Integer> cpuIds = new ArrayList<>();

        if (targetPid > 0 && allowedCpus.isEmpty()) {
            Log.w(TAG, "Cannot read guest Cpus_allowed_list for pid=" + targetPid +
                    "; leaving guest affinity unchanged");
            return cpuIds;
        }

        if (!allowedCpus.isEmpty()) {
            for (int cpu : allowedCpus) {
                if (onlineCpus.isEmpty() || onlineCpus.contains(cpu)) cpuIds.add(cpu);
            }
            // An explicit allowed-list with no online intersection must not be guessed.
            if (cpuIds.isEmpty()) {
                Log.w(TAG, "No online CPUs intersect the process Cpus_allowed_list; affinity disabled");
                return cpuIds;
            }
        } else if (!onlineCpus.isEmpty()) {
            cpuIds.addAll(onlineCpus);
        } else {
            int count = Runtime.getRuntime().availableProcessors();
            for (int cpu = 0; cpu < count; cpu++) cpuIds.add(cpu);
        }

        Map<Integer, Integer> maxFreqs = new HashMap<>();
        for (int cpu : cpuIds) {
            int freq = readIntFromSysfs(
                    "/sys/devices/system/cpu/cpu" + cpu + "/cpufreq/cpuinfo_max_freq");
            if (freq <= 0) {
                freq = readIntFromSysfs(
                        "/sys/devices/system/cpu/cpu" + cpu + "/cpufreq/scaling_max_freq");
            }
            if (freq > 0) maxFreqs.put(cpu, freq);
        }

        // Some Android kernels expose cpufreq data only through policy directories.
        // Expand each policy's max frequency to its related CPUs before deciding that
        // topology information is incomplete.
        readPolicyFrequencies(cpuIds, maxFreqs);

        int maxFreq = 0;
        for (int freq : maxFreqs.values()) {
            if (freq > maxFreq) maxFreq = freq;
        }

        // Do not pin to a partial cluster: every allowed online CPU must have a
        // trustworthy max-frequency value, either per-CPU or via its cpufreq policy.
        if (maxFreq <= 0 || maxFreqs.size() != cpuIds.size()) {
            Log.w(TAG, "CPU frequency topology incomplete (" + maxFreqs.size() + "/" +
                    cpuIds.size() + "); leaving guest affinity unchanged");
            return new ArrayList<>();
        }

        List<Integer> bigCores = new ArrayList<>();
        int threshold = maxFreq * 90 / 100;
        for (int cpu : cpuIds) {
            Integer freq = maxFreqs.get(cpu);
            if (freq != null && freq >= threshold) bigCores.add(cpu);
        }

        Log.d(TAG, "Detected fast CPUs for pid=" + targetPid + ": " + bigCores +
                " allowed=" + cpuIds + " (maxFreq=" + maxFreq +
                " MHz, threshold=" + threshold + " MHz)");
        return bigCores;
    }

    private static void readPolicyFrequencies(List<Integer> cpuIds, Map<Integer, Integer> maxFreqs) {
        File policyRoot = new File("/sys/devices/system/cpu/cpufreq");
        File[] policies = policyRoot.listFiles(
                file -> file.isDirectory() && file.getName().matches("policy\\d+"));
        if (policies == null) return;

        for (File policy : policies) {
            String related = readFirstLine(new File(policy, "related_cpus"));
            if (related.trim().isEmpty()) related = readFirstLine(new File(policy, "affected_cpus"));
            List<Integer> policyCpus = parseCpuList(related.trim().replaceAll("\\s+", ","));
            if (policyCpus.isEmpty()) continue;

            int freq = readIntFromSysfs(new File(policy, "cpuinfo_max_freq").getPath());
            if (freq <= 0) {
                freq = readIntFromSysfs(new File(policy, "scaling_max_freq").getPath());
            }
            if (freq <= 0) continue;

            for (int cpu : policyCpus) {
                if (cpuIds.contains(cpu) && !maxFreqs.containsKey(cpu)) {
                    maxFreqs.put(cpu, freq);
                }
            }
        }
    }

    private static List<Integer> readCpuList(String path) {
        return parseCpuList(readFirstLine(new File(path)));
    }

    private static List<Integer> readAllowedCpuList(int targetPid) {
        String statusPath = targetPid > 0 ? "/proc/" + targetPid + "/status" : "/proc/self/status";
        try (BufferedReader reader = new BufferedReader(new FileReader(statusPath))) {
            String line;
            while ((line = reader.readLine()) != null) {
                if (line.startsWith("Cpus_allowed_list:")) {
                    return parseCpuList(line.substring("Cpus_allowed_list:".length()).trim());
                }
            }
        } catch (Throwable ignored) {}
        return new ArrayList<>();
    }

    static List<Integer> parseCpuList(String value) {
        List<Integer> cpus = new ArrayList<>();
        HashSet<Integer> seen = new HashSet<>();
        if (value == null || value.trim().isEmpty()) return cpus;

        for (String part : value.split(",", -1)) {
            String token = part.trim();
            if (token.isEmpty()) return new ArrayList<>();

            try {
                int separator = token.indexOf('-');
                if (separator < 0) {
                    int cpu = Integer.parseInt(token);
                    if (cpu < 0) return new ArrayList<>();
                    if (seen.add(cpu)) cpus.add(cpu);
                } else {
                    if (separator != token.lastIndexOf('-')) return new ArrayList<>();
                    int first = Integer.parseInt(token.substring(0, separator).trim());
                    int last = Integer.parseInt(token.substring(separator + 1).trim());
                    if (first < 0 || last < first || (long) last - first > 4096L) {
                        return new ArrayList<>();
                    }
                    for (int cpu = first; ; cpu++) {
                        if (seen.add(cpu)) cpus.add(cpu);
                        if (cpu == last) break;
                    }
                }
            } catch (NumberFormatException ignored) {
                // A partial CPU mask is unsafe: reject the entire kernel-provided list.
                return new ArrayList<>();
            }
        }

        java.util.Collections.sort(cpus);
        return cpus;
    }

    public static String getBigCoreCpuList() {
        List<Integer> bigCores = detectBigCoreIndices();
        if (bigCores.isEmpty()) return "";
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < bigCores.size(); i++) {
            if (i > 0) sb.append(",");
            sb.append(bigCores.get(i));
        }
        return sb.toString();
    }

    public static int getBigCoreMask() {
        return getBigCoreMask(0);
    }

    private static int getBigCoreMask(int targetPid) {
        List<Integer> bigCores = detectBigCoreIndices(targetPid);
        int mask = 0;
        for (int core : bigCores) {
            if (core >= 0 && core < Integer.SIZE) mask |= (1 << core);
        }
        return mask;
    }

    public static synchronized int applyBigCoreAffinity(int guestRootPid) {
        if (guestRootPid <= 0) return 0;
        long rootStartTime = ProcIdentity.readStartTime(guestRootPid);
        if (rootStartTime <= 0) return 0;
        ConcurrentHashMap<Integer, Long> sessionStartTimes = originalAffinityStartTimes.get(guestRootPid);
        if (sessionStartTimes == null ||
                !Long.valueOf(rootStartTime).equals(sessionStartTimes.get(guestRootPid))) {
            // Without a matching root identity, a saved mask may belong to a recycled PID.
            originalAffinityMasks.remove(guestRootPid);
            originalAffinityStartTimes.remove(guestRootPid);
        }
        int mask = getBigCoreMask(guestRootPid);
        if (mask == 0) return 0;

        List<Integer> childPids = collectGuestPids(guestRootPid);
        ConcurrentHashMap<Integer, Integer> sessionMasks =
                originalAffinityMasks.computeIfAbsent(guestRootPid, key -> new ConcurrentHashMap<>());
        sessionStartTimes = originalAffinityStartTimes.computeIfAbsent(guestRootPid, key -> new ConcurrentHashMap<>());
        boolean newSession = !sessionMasks.containsKey(guestRootPid);
        Integer savedRootMask = sessionMasks.get(guestRootPid);
        int originalRootMask = savedRootMask != null ? savedRootMask : getAllowedCpuMask(guestRootPid);
        if (originalRootMask == 0) {
            if (sessionMasks.isEmpty()) {
                originalAffinityMasks.remove(guestRootPid, sessionMasks);
                originalAffinityStartTimes.remove(guestRootPid);
            }
            Log.w(TAG, "Cannot save original affinity for guest pid=" + guestRootPid +
                    "; leaving affinity unchanged");
            return 0;
        }
        sessionMasks.putIfAbsent(guestRootPid, originalRootMask);
        sessionStartTimes.putIfAbsent(guestRootPid, rootStartTime);

        // Save each existing process's own mask before changing it. Newly created
        // children inherit the root's big-core mask, so restore them to the root mask.
        for (int pid : childPids) {
            long childStartTime = ProcIdentity.readStartTime(pid);
            if (childStartTime <= 0) continue;
            Long savedStartTime = sessionStartTimes.get(pid);
            if (savedStartTime != null && savedStartTime.longValue() != childStartTime) {
                sessionMasks.remove(pid);
                sessionStartTimes.remove(pid);
            }
            if (sessionMasks.containsKey(pid)) continue;
            int originalMask = getAllowedCpuMask(pid);
            if (originalMask == 0 || (!newSession && originalMask == mask)) {
                originalMask = originalRootMask;
            }
            sessionMasks.putIfAbsent(pid, originalMask);
            sessionStartTimes.putIfAbsent(pid, childStartTime);
        }

        int count = 0;
        if (ProcIdentity.readStartTime(guestRootPid) == rootStartTime && ProcessHelper.setLinuxAffinity(guestRootPid, mask)) {
            count++;
        }
        for (int pid : childPids) {
            Long expectedStartTime = sessionStartTimes.get(pid);
            if (expectedStartTime != null && ProcIdentity.readStartTime(pid) == expectedStartTime &&
                    ProcessHelper.setLinuxAffinity(pid, mask)) count++;
        }
        Log.d(TAG, "Applied Big-Core affinity (mask=0x" + Integer.toHexString(mask) +
                ") to " + count + " processes");
        return count;
    }

    public static synchronized boolean hasPendingAffinityRestore(int guestRootPid) {
        return guestRootPid > 0 && originalAffinityMasks.containsKey(guestRootPid);
    }

    /**
     * Retry every identity-tracked affinity snapshot, including sessions whose
     * guest root PID is no longer the currently active session.
     */
    public static synchronized int restoreAllPendingGuestAffinities() {
        int restored = 0;
        for (int guestRootPid : new ArrayList<>(originalAffinityMasks.keySet())) {
            restored += restoreGuestAffinity(guestRootPid);
        }
        return restored;
    }

    public static synchronized int restoreGuestAffinity(int guestRootPid) {
        if (guestRootPid <= 0) return 0;
        ConcurrentHashMap<Integer, Integer> sessionMasks = originalAffinityMasks.get(guestRootPid);
        if (sessionMasks == null) return 0;

        if (!new File("/proc/" + guestRootPid).exists()) {
            return restoreOrphanedGuestAffinity(guestRootPid, sessionMasks,
                    originalAffinityStartTimes.get(guestRootPid), "guest root exited");
        }
        ConcurrentHashMap<Integer, Long> sessionStartTimes = originalAffinityStartTimes.get(guestRootPid);
        Long expectedRootStartTime = sessionStartTimes != null ? sessionStartTimes.get(guestRootPid) : null;
        if (expectedRootStartTime == null || ProcIdentity.readStartTime(guestRootPid) != expectedRootStartTime) {
            return restoreOrphanedGuestAffinity(guestRootPid, sessionMasks,
                    sessionStartTimes, "guest root identity changed or missing");
        }
        Integer rootMask = sessionMasks.get(guestRootPid);
        if (rootMask == null || rootMask == 0) return 0;

        List<Integer> currentChildren = collectGuestPids(guestRootPid);
        HashSet<Integer> currentChildSet = new HashSet<>(currentChildren);
        HashSet<Integer> restoreTargets = new HashSet<>(sessionMasks.keySet());
        restoreTargets.remove(guestRootPid);
        restoreTargets.addAll(currentChildren);

        int count = 0;
        boolean allRestored = false;
        if (ProcIdentity.readStartTime(guestRootPid) == expectedRootStartTime) {
            allRestored = ProcessHelper.setLinuxAffinity(guestRootPid, rootMask);
            if (allRestored) count++;
        }

        for (int pid : restoreTargets) {
            Long expectedStartTime = sessionStartTimes.get(pid);
            long currentStartTime = ProcIdentity.readStartTime(pid);
            if (expectedStartTime != null && currentStartTime != expectedStartTime) {
                sessionMasks.remove(pid);
                sessionStartTimes.remove(pid);
                continue;
            }
            if (currentStartTime <= 0) {
                sessionMasks.remove(pid);
                sessionStartTimes.remove(pid);
                continue;
            }
            // A newly-created current descendant has no snapshot and inherited the
            // root's temporary mask. Reparented descendants are restored only when
            // their previously captured start-time identity still matches.
            if (expectedStartTime == null) {
                if (!currentChildSet.contains(pid)) continue;
                sessionStartTimes.put(pid, currentStartTime);
                expectedStartTime = currentStartTime;
            }
            // Persist the fallback mask before attempting taskset. If restoration
            // fails and this child later reparents, the orphaned-descendant path must
            // still know both its original mask and its identity.
            int originalMask = sessionMasks.computeIfAbsent(pid, key -> rootMask);
            if (ProcIdentity.readStartTime(pid) != expectedStartTime) {
                sessionMasks.remove(pid);
                sessionStartTimes.remove(pid);
                continue;
            }
            if (ProcessHelper.setLinuxAffinity(pid, originalMask)) {
                count++;
            } else {
                allRestored = false;
            }
        }

        if (allRestored) {
            originalAffinityMasks.remove(guestRootPid, sessionMasks);
            originalAffinityStartTimes.remove(guestRootPid, sessionStartTimes);
        }
        Log.d(TAG, "Restored guest affinity on " + count +
                " processes; complete=" + allRestored);
        return count;
    }

    private static int restoreOrphanedGuestAffinity(int guestRootPid,
            ConcurrentHashMap<Integer, Integer> sessionMasks,
            ConcurrentHashMap<Integer, Long> sessionStartTimes, String reason) {
        if (sessionStartTimes == null) {
            originalAffinityMasks.remove(guestRootPid, sessionMasks);
            originalAffinityStartTimes.remove(guestRootPid);
            Log.w(TAG, "Cannot verify orphaned guest descendants after " + reason +
                    "; discarded unverifiable affinity snapshots for pid=" + guestRootPid);
            return 0;
        }

        int rootMask = sessionMasks.getOrDefault(guestRootPid, 0);
        sessionMasks.remove(guestRootPid);
        sessionStartTimes.remove(guestRootPid);

        int restored = 0;
        boolean complete = true;
        for (int pid : new HashSet<>(sessionMasks.keySet())) {
            Long expectedStartTime = sessionStartTimes.get(pid);
            long currentStartTime = ProcIdentity.readStartTime(pid);
            if (expectedStartTime == null || currentStartTime <= 0 ||
                    currentStartTime != expectedStartTime) {
                sessionMasks.remove(pid);
                sessionStartTimes.remove(pid);
                continue;
            }

            int originalMask = sessionMasks.getOrDefault(pid, rootMask);
            if (originalMask == 0 || ProcIdentity.readStartTime(pid) != expectedStartTime ||
                    !ProcessHelper.setLinuxAffinity(pid, originalMask)) {
                complete = false;
                continue;
            }

            sessionMasks.remove(pid);
            sessionStartTimes.remove(pid);
            restored++;
        }

        if (sessionMasks.isEmpty()) {
            originalAffinityMasks.remove(guestRootPid, sessionMasks);
            originalAffinityStartTimes.remove(guestRootPid, sessionStartTimes);
        } else {
            complete = false;
        }

        Log.w(TAG, "Restored " + restored + " identity-verified orphaned guest process(es) after " +
                reason + "; complete=" + complete);
        return restored;
    }

    private static int getAllowedCpuMask(int targetPid) {
        if (targetPid <= 0) return 0;

        List<Integer> onlineCpus = readCpuList("/sys/devices/system/cpu/online");
        List<Integer> allowedCpus = readAllowedCpuList(targetPid);
        if (allowedCpus.isEmpty()) {
            Log.w(TAG, "Cannot save affinity for pid=" + targetPid +
                    " because its Cpus_allowed_list is unavailable");
            return 0;
        }

        int mask = 0;
        for (int cpu : allowedCpus) {
            if ((onlineCpus.isEmpty() || onlineCpus.contains(cpu)) &&
                    cpu >= 0 && cpu < Integer.SIZE) {
                mask |= (1 << cpu);
            }
        }
        return mask;
    }

    private static List<Integer> collectGuestPids(int rootPid) {
        List<Integer> result = new ArrayList<>();
        File proc = new File("/proc");
        File[] procDirs = proc.listFiles(f -> f.isDirectory() && f.getName().matches("\\d+"));
        if (procDirs == null) return result;

        Map<Integer, Integer> ppidOf = new HashMap<>();
        List<Integer> pids = new ArrayList<>();

        for (File d : procDirs) {
            try {
                int pid = Integer.parseInt(d.getName());
                File statFile = new File(d, "stat");
                if (!statFile.exists()) continue;
                String stat = readFirstLine(statFile);
                int rp = stat.lastIndexOf(')');
                if (rp >= 0 && rp + 2 < stat.length()) {
                    String[] after = stat.substring(rp + 2).trim().split("\\s+");
                    if (after.length >= 2) {
                        int ppid = Integer.parseInt(after[1]);
                        ppidOf.put(pid, ppid);
                        pids.add(pid);
                    }
                }
            } catch (Throwable ignored) {}
        }

        HashSet<Integer> subtree = new HashSet<>();
        subtree.add(rootPid);
        boolean changed = true;
        while (changed) {
            changed = false;
            for (int pid : pids) {
                if (!subtree.contains(pid)) {
                    Integer pp = ppidOf.get(pid);
                    if (pp != null && subtree.contains(pp)) {
                        subtree.add(pid);
                        result.add(pid);
                        changed = true;
                    }
                }
            }
        }
        return result;
    }

    private static int readIntFromSysfs(String path) {
        try (BufferedReader reader = new BufferedReader(new FileReader(path))) {
            String line = reader.readLine();
            if (line != null) {
                return (int) (Long.parseLong(line.trim()) / 1000); // kHz -> MHz
            }
        } catch (Throwable ignored) {}
        return 0;
    }

    private static String readFirstLine(File file) {
        try (BufferedReader reader = new BufferedReader(new FileReader(file))) {
            String line = reader.readLine();
            return line != null ? line : "";
        } catch (Throwable t) {
            return "";
        }
    }
}
