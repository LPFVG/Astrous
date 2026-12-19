package com.astrous.phone;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;


final class WatchAudio {
    private static final int[] INDEX = {-1,-1,-1,-1,2,4,6,8};
    private static final int[] STEP = {
        7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,
        88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,
        598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,
        3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,
        12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
    private final ByteBuffer wav = ByteBuffer.allocate(44 + 16000 * 2 * 6).order(ByteOrder.LITTLE_ENDIAN);
    private int sample, index, count;
    WatchAudio() { wav.position(44); }
    void append(int offset, int samples, byte[] packed) {
        if (count != offset || samples < 1 || samples > wav.remaining()/2 || packed.length != (samples+1)/2)
            throw new IllegalArgumentException("Incomplete audio");
        for (int i=0;i<samples;i++) {
            int code = (packed[i/2] >> (4*(i%2))) & 15;
            int step = STEP[index], delta = step>>3;
            if ((code&4)!=0) delta+=step;
            if ((code&2)!=0) delta+=step>>1;
            if ((code&1)!=0) delta+=step>>2;
            sample = Math.max(-32768, Math.min(32767, sample + ((code&8)!=0 ? -delta : delta)));
            index = Math.max(0, Math.min(88, index + INDEX[code&7]));
            wav.putShort((short)sample);
        }
        count+=samples;
    }
    byte[] finish(int total) {
        if (count == 0 || count != total) throw new IllegalArgumentException("Incomplete audio");
        int size = count*2;
        wav.rewind();
        wav.putInt(0x46464952).putInt(36+size).putInt(0x45564157).putInt(0x20746d66).putInt(16);
        wav.putShort((short)1).putShort((short)1).putInt(16000).putInt(32000);
        wav.putShort((short)2).putShort((short)16).putInt(0x61746164).putInt(size);
        return java.util.Arrays.copyOf(wav.array(),44+size);
    }
}
