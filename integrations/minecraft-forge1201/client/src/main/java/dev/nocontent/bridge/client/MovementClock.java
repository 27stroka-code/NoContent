package dev.nocontent.bridge.client;
/** Absolute deadlines prevent frame quantization from slowing the motion clock. */
final class MovementClock {
    static final long PERIOD=50_000_000L;
    private long next;
    private boolean started;
    void clear(){started=false;}
    long poll(long now){
        if(!started){started=true;next=now;}
        if(now<next)return Long.MIN_VALUE;
        long step=next;next+=PERIOD;
        // Do not replay seconds of stale controls after a long stall.
        if(now-step>3*PERIOD){step=now;next=now+PERIOD;}
        return step;
    }
}
