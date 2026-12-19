#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>



class RelayBuffer {
    static constexpr uint32_t Size=2048;
    uint8_t data[Size];
    std::atomic<uint32_t> head{0}, tail{0};
    uint8_t &at(uint32_t i) { return data[i % Size]; }
public:
    bool push(const void *src, unsigned len) {
        uint32_t i=head.load(std::memory_order_relaxed);
        if (!src || !len || len>511 || i-tail.load()+len+2>Size) return false;
        at(i++)=uint8_t(len);
        at(i++)=uint8_t(len>>8);
        auto bytes=static_cast<const uint8_t*>(src);
        for (unsigned j=0;j<len;j++) at(i++)=bytes[j];
        head.store(i);
        return true;
    }
    bool read(char *out,int capacity) {
        if (!out || capacity<1) return false;
        uint32_t i=tail.load(std::memory_order_relaxed), end=head.load();
        int n=0;
        while (i!=end) {
            int len=at(i) | (int(at(i+1))<<8);
            if (n+len>=capacity) break;
            i+=2;
            while (len--) out[n++]=at(i++);
        }
        tail.store(i);
        out[n]='\0';
        return n!=0;
    }
    void clear() { tail.store(head.load()); } 
};
