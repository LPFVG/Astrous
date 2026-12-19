package com.astrous.phone;

import java.nio.charset.StandardCharsets;


final class RelayText {
    private final StringBuilder pending = new StringBuilder();
    private int inFlight;

    void clear() { pending.setLength(0); inFlight = 0; }
    int size() { return pending.length(); }
    boolean busy() { return inFlight > 0; }
    void append(String text) { pending.append(text); }
    void acknowledge() { pending.delete(0, inFlight); inFlight = 0; }
    void retry() { inFlight = 0; }

    byte[] next(int limit) {
        if (busy() || pending.length() == 0) return null;
        int end = 0;
        for (int size = 0; end < pending.length();) {
            int cp = pending.codePointAt(end);
            if (Character.isHighSurrogate(pending.charAt(end)) && end + 1 == pending.length()) break;
            size += cp < 128 ? 1 : cp < 2048 ? 2 : cp < 65536 ? 3 : 4;
            if (size > limit) break;
            end += Character.charCount(cp);
        }
        if (end == 0) return null;
        inFlight = end;
        return pending.substring(0, end).getBytes(StandardCharsets.UTF_8);
    }
}
