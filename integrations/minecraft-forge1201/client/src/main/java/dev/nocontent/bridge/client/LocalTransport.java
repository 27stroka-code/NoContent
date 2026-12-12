package dev.nocontent.bridge.client;

import com.google.gson.*;
import java.io.*;
import java.net.*;
import java.nio.file.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.*;

/** Two bounded mailboxes: newest frame/snapshot wins, input edges remain ordered. */
final class LocalTransport implements AutoCloseable {
    private record Frame(int type,byte[] bytes){}
    private final AtomicReference<Frame> latestFrame=new AtomicReference<>();
    private final AtomicReference<String> latestState=new AtomicReference<>();
    private final AtomicLong latestAck=new AtomicLong();
    private final ArrayBlockingQueue<byte[]> framePool=new ArrayBlockingQueue<>(3);
    private final Semaphore wake=new Semaphore(0);
    private final java.util.ArrayDeque<JsonObject> commands=new java.util.ArrayDeque<>();
    private volatile boolean running=true, attached=false,renderFeedback=false;
    private volatile Socket socket;
    private volatile long generation;
    private final Thread worker;
    LocalTransport(Path endpoint,Path profileEndpoint) {
        this(endpoint,profileEndpoint,version("minecraft"),version("forge"));
    }
    LocalTransport(Path endpoint,Path profileEndpoint,String minecraft,String neoforge) {
        worker=daemon("NoContent-local-bridge",() -> run(endpoint,profileEndpoint,minecraft,neoforge));
    }
    private static Thread daemon(String name,Runnable task){Thread thread=new Thread(task,name);thread.setDaemon(true);thread.start();return thread;}
    boolean attached(){return attached;}
    long generation(){return generation;}
    byte[] frameBuffer(int size){byte[] b;while((b=framePool.poll())!=null)if(b.length==size)return b;return new byte[size];}
    private void recycle(byte[] frame){if(frame!=null)framePool.offer(frame);}
    boolean renderFeedback(){return renderFeedback;}
    private void recycle(Frame frame){if(frame!=null)recycle(frame.bytes);}
    void frame(byte[] frame){enqueueFrame(3,frame);}
    void timedFrame(byte[] frame){enqueueFrame(6,frame);}
    private void enqueueFrame(int type,byte[] bytes){recycle(latestFrame.getAndSet(new Frame(type,bytes)));wake.release();}
    void state(JsonObject state){latestState.set(state.toString());wake.release();}
    void acknowledge(long id){if(id>0){latestAck.accumulateAndGet(id,Math::max);wake.release();}}
    JsonObject poll(){synchronized(commands){return commands.poll();}}
    private boolean offer(JsonObject command){
        synchronized(commands){
            JsonObject tail=commands.peekLast();
            boolean relative=command.has("kind")&&command.get("kind").getAsString().equals("mouse")&&command.get("value").getAsString().equals("relative");
            if(relative&&tail!=null&&tail.get("kind").getAsString().equals("mouse")&&tail.get("value").getAsString().equals("relative")){
                // Sum consecutive raw motion, never move it across a button/key edge.
                tail.addProperty("a",tail.get("a").getAsDouble()+command.get("a").getAsDouble());
                tail.addProperty("b",tail.get("b").getAsDouble()+command.get("b").getAsDouble());
                if(command.has("id"))tail.add("id",command.get("id"));return true;
            }
            if(commands.size()>=256)return false;commands.addLast(command);return true;
        }
    }
    private void run(Path primaryEndpoint,Path profileEndpoint,String minecraft,String neoforge){
        String lastError="";
        long attempt=0;
        while(running){
            try {
                // Rotate candidates when both exist, so an old crash file cannot
                // prevent connection to the currently active host. An explicit
                // JVM endpoint opts out of profile discovery (including QA).
                boolean local=profileEndpoint!=null&&Files.isRegularFile(profileEndpoint);
                Path endpoint=local&&(!Files.isRegularFile(primaryEndpoint)||(attempt++&1)==0)?profileEndpoint:primaryEndpoint;
                JsonObject config=JsonParser.parseString(Files.readString(endpoint)).getAsJsonObject();
                if(config.get("protocol").getAsInt()!=1||!config.get("host").getAsString().equals("127.0.0.1"))throw new IOException("endpoint_profile");
                try(Socket current=new Socket()){
                    socket=current;current.connect(new InetSocketAddress(InetAddress.getByName("127.0.0.1"),config.get("port").getAsInt()),1500);
                    current.setTcpNoDelay(true);current.setSoTimeout(3000);
                    var out=new DataOutputStream(new BufferedOutputStream(current.getOutputStream(),65536));
                    var in=new DataInputStream(new BufferedInputStream(current.getInputStream(),8192));
                    JsonObject hello=new JsonObject();hello.addProperty("protocol",1);hello.addProperty("token",config.get("token").getAsString());hello.addProperty("minecraft",minecraft);hello.addProperty("loader","forge");hello.addProperty("loaderVersion",neoforge);
                    send(out,1,hello.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
                    var accepted=new CountDownLatch(1);
                    // This reader never waits for the pixel writer. Mouse/key edges
                    // can arrive even while a large frame is blocked in send().
                    daemon("NoContent-input-reader",()->{
                        try{readReplies(in,accepted);}catch(Exception ignored){}finally{try{current.close();}catch(IOException ignored){}}
                    });
                    if(!accepted.await(3,TimeUnit.SECONDS)||current.isClosed())throw new IOException("hello_timeout");
                    ++generation;attached=true;
                    long heartbeat=System.nanoTime();
                    while(running&&!current.isClosed()){
                        long ack=latestAck.getAndSet(0);if(ack>0)send(out,5,("{\"id\":"+ack+"}").getBytes(java.nio.charset.StandardCharsets.UTF_8));
                        String state=latestState.getAndSet(null);
                        if(state!=null)send(out,2,state.getBytes(java.nio.charset.StandardCharsets.UTF_8));
                        Frame frame=latestFrame.getAndSet(null);
                        if(frame!=null)try{send(out,frame.type,frame.bytes);}finally{recycle(frame);}
                        if(System.nanoTime()-heartbeat>500_000_000L){send(out,4,new byte[0]);heartbeat=System.nanoTime();}
                        if(state==null&&frame==null&&ack==0){wake.tryAcquire(100,TimeUnit.MILLISECONDS);wake.drainPermits();}
                    }
                }
            }catch(Exception ignored){
                // Endpoint includes a bearer secret: exceptions/JSON must never enter logs.
                String error=ignored.getClass().getSimpleName();if(!lastError.equals(error)){System.err.println("[NoContent] local IPC retry: "+error);lastError=error;}
            }finally{attached=false;renderFeedback=false;socket=null;recycle(latestFrame.getAndSet(null));latestState.set(null);latestAck.set(0);synchronized(commands){commands.clear();}}
            try{Thread.sleep(500);}catch(InterruptedException ignored){Thread.currentThread().interrupt();return;}
        }
    }
    private static void send(DataOutputStream out,int type,byte[] data)throws IOException{
        out.writeInt(data.length+1);out.writeByte(type);out.write(data);out.flush();
    }
    static String version(String id){return net.minecraftforge.fml.ModList.get().getMods().stream().filter(m->m.getModId().equals(id)).findFirst().orElseThrow().getVersion().toString();}
    private void readReplies(DataInputStream in,CountDownLatch accepted)throws IOException{
        while(running){
            int size=in.readInt();if(size<1||size>4096)throw new IOException("reply_limit");int type=in.readUnsignedByte();byte[] data=in.readNBytes(size-1);if(data.length!=size-1)throw new EOFException();
            if(type==18){if(accepted.getCount()>0)renderFeedback=JsonParser.parseString(new String(data,java.nio.charset.StandardCharsets.UTF_8)).getAsJsonObject().has("renderInputAck");accepted.countDown();continue;}if(type!=16)throw new IOException("reply_type");
            JsonObject command=JsonParser.parseString(new String(data,java.nio.charset.StandardCharsets.UTF_8)).getAsJsonObject();
            if(!offer(command))throw new IOException("input_backpressure");
        }
    }
    public void close(){running=false;attached=false;var s=socket;if(s!=null)try{s.close();}catch(IOException ignored){}worker.interrupt();}
}
