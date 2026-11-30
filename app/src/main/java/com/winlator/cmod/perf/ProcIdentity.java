package com.winlator.cmod.perf;

import java.io.BufferedReader;
import java.io.FileReader;

/** Reads Linux task identity without being confused by spaces or ')' in comm. */
final class ProcIdentity {
    private ProcIdentity() {}

    static long readStartTime(int pid) {
        if (pid <= 0) return -1L;
        try (BufferedReader reader = new BufferedReader(new FileReader("/proc/" + pid + "/stat"))) {
            String stat = reader.readLine();
            if (stat == null) return -1L;
            int closeParen = stat.lastIndexOf(')');
            if (closeParen < 0 || closeParen + 2 >= stat.length()) return -1L;
            String[] fields = stat.substring(closeParen + 2).trim().split("\\s+");
            // The substring starts at field 3 (state); starttime is field 22.
            if (fields.length <= 19) return -1L;
            return Long.parseLong(fields[19]);
        } catch (Throwable ignored) {
            return -1L;
        }
    }
}
