package dev.nocontent.bridge.client;

import com.google.gson.*;
import java.io.*;
import java.net.*;
import java.nio.file.*;
import java.util.concurrent.*;

/** Real loopback backpressure; no renderer, server or account is touched. */
public final class TransportTest {
    static void check(boolean ok,String message){if(!ok)throw new AssertionError(message);}
    static void send(DataOutputStream out,int type,String json)throws Exception{byte[] data=json.getBytes(java.nio.charset.StandardCharsets.UTF_8);out.writeInt(data.length+1);out.writeByte(type);out.write(data);out.flush();}
    public static void main(String[] args)throws Exception{
        Path dir=Files.createTempDirectory("nc-transport-"),endpoint=dir.resolve("endpoint.json");
        try(var server=new ServerSocket(0,1,InetAddress.getLoopbackAddress())){
            Files.writeString(endpoint,"{\"protocol\":1,\"host\":\"127.0.0.1\",\"port\":"+server.getLocalPort()+",\"token\":\"test-only\"}");
            try(var transport=new LocalTransport(endpoint,null,"1.20.1","47.4.28");var peer=server.accept()){
                peer.setSoTimeout(3000);peer.setTcpNoDelay(true);peer.setReceiveBufferSize(8192);
                var in=new DataInputStream(peer.getInputStream());var out=new DataOutputStream(peer.getOutputStream());
                int helloSize=in.readInt();check(in.readUnsignedByte()==1,"hello type");var hello=JsonParser.parseString(new String(in.readNBytes(helloSize-1),java.nio.charset.StandardCharsets.UTF_8)).getAsJsonObject();check(hello.get("minecraft").getAsString().equals("1.20.1")&&hello.get("loader").getAsString().equals("forge")&&hello.get("loaderVersion").getAsString().equals("47.4.28")&&!hello.has("neoforge"),"truthful Forge handshake");send(out,18,"{}");
                long until=System.nanoTime()+2_000_000_000L;while(!transport.attached()&&System.nanoTime()<until)Thread.sleep(1);check(transport.attached(),"authenticated attach");
                byte[] frame=transport.frameBuffer(1920*1080*4+12);transport.frame(frame);
                check(in.readInt()==frame.length+1&&in.readUnsignedByte()==3,"Full HD frame started");
                // Deliberately stop reading 8 MB. The pixel writer cannot finish.
                Thread.sleep(30);long started=System.nanoTime();
                send(out,16,"{\"kind\":\"key\",\"value\":\"87\",\"a\":0,\"b\":0,\"id\":1}");
                JsonObject command=null;while(command==null&&System.nanoTime()-started<500_000_000L){command=transport.poll();if(command==null)Thread.sleep(1);}
                check(command!=null&&command.get("a").getAsInt()==0,"release input must arrive while frame writer is blocked");
                double latency=(System.nanoTime()-started)/1e6;check(latency<250,"input cannot wait for image transfer");
                System.out.printf("PASS concurrent input during blocked Full HD upload: %.3f ms%n",latency);
                for(int n=0;n<1000;n++)send(out,16,"{\"kind\":\"mouse\",\"value\":\"relative\",\"a\":1,\"b\":-0.5,\"id\":"+(n+2)+"}");
                send(out,16,"{\"kind\":\"key\",\"value\":\"32\",\"a\":1,\"b\":0,\"id\":1002}");
                // Wait for the reader, without polling half a coalesced run.
                Thread.sleep(50);JsonObject motion=transport.poll(),edge=transport.poll();
                check(motion!=null&&motion.get("a").getAsDouble()==1000&&motion.get("b").getAsDouble()==-500,"1000 Hz motion must preserve the sum without filling the queue");
                check(edge!=null&&edge.get("kind").getAsString().equals("key"),"mouse coalescing cannot cross a key edge");
                System.out.println("PASS 1000 raw mouse packets coalesced losslessly before ordered key edge");
                // Newest pending pixels replace older ones without growing a queue.
                byte[] older=transport.frameBuffer(16),newer=transport.frameBuffer(16);transport.frame(older);transport.frame(newer);
            }
        }finally{Files.deleteIfExists(endpoint);Files.deleteIfExists(dir);}
    }
}
