package com.astrous.phone;

import java.util.Base64;

final class WatchSample {
    static byte[] unpack(String data) {
        if(data.length()!=40)return null;
        try {
            byte[] b=Base64.getDecoder().decode(data);
            if(b.length!=30 || (b[4]&255)>63 || (b[5]&255)>100 || (b[10]&255)>5
                    || (b[27]&255)>100 || (b[28]&255)>3 || time(b)==0)return null;
            return b;
        } catch(IllegalArgumentException malformed){return null;}
    }
    static long time(byte[] b){
        long t=0;
        for(int i=3;i>=0;--i)t=(t<<8)|(b[i]&255);
        return t;
    }
}
