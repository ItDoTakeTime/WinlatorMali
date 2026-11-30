package com.winlator.cmod.perf;

import java.io.BufferedReader;
import java.io.FileReader;

/** Reads Linux task identity without being confused by spaces or ')' in comm. */
final class ProcIdentity {
    private ProcIdentity() {}

    static long readStartTime(int pid) {
        if (pid <= 0) return -1L;
        try (BufferedReader reader = new BufferedReader(new FileReader("/proc/" + pid + "/stat"))) {
            return parseStartTime(reader.readLine());
        } catch (Throwable ignored) {
            return -1L;
        }
    }

    /**
     * Parses field 22 (starttime) from procfs stat text. The comm field is
     * parenthesized but may itself contain spaces and closing parentheses, so
     * parsing must begin after its final closing parenthesis.
     */
    static long parseStartTime(String stat) {
        if (stat == null || stat.isEmpty()) return -1L;
        int closeParen = stat.lastIndexOf(')');
        if (closeParen < 0 || closeParen + 1 >= stat.length()) return -1L;

        String remaining = stat.substring(closeParen + 1).trim();
        if (remaining.isEmpty()) return -1L;
        String[] fields = remaining.split("\\s+");
        // The first token is field 3 (state); starttime is field 22.
        if (fields.length <= 19) return -1L;
        try {
            long startTime = Long.parseLong(fields[19]);
            return startTime >= 0 ? startTime : -1L;
        } catch (NumberFormatException ignored) {
            return -1L;
        }
    }
}
