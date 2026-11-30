package com.winlator.cmod.perf;

import org.junit.Test;

import static org.junit.Assert.assertEquals;

public class ProcIdentityTest {
    @Test
    public void parsesStartTimeWhenCommContainsSpacesAndClosingParentheses() {
        String stat = statLine("wine worker ) helper", "987654321");
        assertEquals(987654321L, ProcIdentity.parseStartTime(stat));
    }

    @Test
    public void parsesStartTimeFromOrdinaryComm() {
        assertEquals(42L, ProcIdentity.parseStartTime(statLine("box64", "42")));
    }

    @Test
    public void rejectsNullAndMalformedStatLines() {
        assertEquals(-1L, ProcIdentity.parseStartTime(null));
        assertEquals(-1L, ProcIdentity.parseStartTime(""));
        assertEquals(-1L, ProcIdentity.parseStartTime("123 no-parentheses S 1"));
        assertEquals(-1L, ProcIdentity.parseStartTime("123 (short) S 1 2 3"));
    }

    @Test
    public void rejectsNonNumericAndNegativeStartTime() {
        assertEquals(-1L, ProcIdentity.parseStartTime(statLine("wine", "not-a-number")));
        assertEquals(-1L, ProcIdentity.parseStartTime(statLine("wine", "-7")));
    }

    private static String statLine(String comm, String startTime) {
        String[] fields = new String[20];
        fields[0] = "S";
        for (int i = 1; i < fields.length - 1; i++) {
            fields[i] = Integer.toString(i);
        }
        fields[19] = startTime;
        return "4242 (" + comm + ") " + String.join(" ", fields);
    }
}
