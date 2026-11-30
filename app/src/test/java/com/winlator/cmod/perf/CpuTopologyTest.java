package com.winlator.cmod.perf;

import org.junit.Test;

import java.util.Arrays;
import java.util.Collections;

import static org.junit.Assert.assertEquals;

public class CpuTopologyTest {
    @Test
    public void parsesSingleCpusAndRangesInSortedOrder() {
        assertEquals(Arrays.asList(0, 1, 2, 4, 5, 7),
                CpuTopology.parseCpuList("7,0-2,4-5"));
    }

    @Test
    public void acceptsWhitespaceAndDeduplicatesOverlappingRanges() {
        assertEquals(Arrays.asList(0, 1, 2, 3, 4),
                CpuTopology.parseCpuList(" 0-2, 2-4 "));
    }

    @Test
    public void rejectsEntireListWhenAnyTokenIsMalformed() {
        assertEquals(Collections.emptyList(), CpuTopology.parseCpuList("0-3,bad,4-7"));
        assertEquals(Collections.emptyList(), CpuTopology.parseCpuList("0-3,,4-7"));
        assertEquals(Collections.emptyList(), CpuTopology.parseCpuList("0-3,8-"));
        assertEquals(Collections.emptyList(), CpuTopology.parseCpuList("0--3"));
    }

    @Test
    public void rejectsNegativeReversedAndUnboundedRanges() {
        assertEquals(Collections.emptyList(), CpuTopology.parseCpuList("-1,0-3"));
        assertEquals(Collections.emptyList(), CpuTopology.parseCpuList("4-2"));
        assertEquals(Collections.emptyList(), CpuTopology.parseCpuList("0-4097"));
    }

    @Test
    public void parsesRangesAtIntegerLimitWithoutOverflow() {
        assertEquals(Arrays.asList(Integer.MAX_VALUE - 1, Integer.MAX_VALUE),
                CpuTopology.parseCpuList("2147483646-2147483647"));
    }

    @Test
    public void handlesNullAndEmptyLists() {
        assertEquals(Collections.emptyList(), CpuTopology.parseCpuList(null));
        assertEquals(Collections.emptyList(), CpuTopology.parseCpuList(""));
        assertEquals(Collections.emptyList(), CpuTopology.parseCpuList("   "));
    }
}
