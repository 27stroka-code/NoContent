package dev.nocontent.bridge.client;

import com.google.gson.*;
import dev.nocontent.bridge.Wire;
import dev.nocontent.bridge.PlayerShape;
import dev.nocontent.bridge.client.mixin.*;
import net.minecraft.client.*;
import net.minecraft.client.gui.screens.*;
import net.minecraft.client.multiplayer.*;
import net.minecraft.client.multiplayer.resolver.ServerAddress;
import net.minecraft.network.chat.Component;
import net.minecraftforge.api.distmarker.Dist;
import net.minecraftforge.eventbus.api.IEventBus;
import net.minecraftforge.fml.common.Mod;
import net.minecraftforge.fml.ModList;
import net.minecraftforge.fml.loading.FMLPaths;
import net.minecraftforge.common.MinecraftForge;
import net.minecraftforge.client.event.*;
import net.minecraftforge.network.PacketDistributor;
import net.minecraftforge.event.TickEvent;
import org.lwjgl.glfw.GLFW;
import org.lwjgl.opengl.GL11;
import org.lwjgl.system.MemoryUtil;
import java.nio.*;
import java.nio.file.*;
import java.util.*;

public final class BridgeClient {
    private static BridgeClient instance;
    private final Minecraft mc=Minecraft.getInstance();
    private LocalTransport ipc;
    private ByteBuffer pixels;
    private long nextCapture,sequence,frameSequence,inputSequence,lastAuthority;
    private Screen publishedScreen;
    private long lastStatePublished;
    private boolean serverCrouched;
    private final MovementPrediction prediction=new MovementPrediction();
    private long appliedInput;
    private final MovementClock movementClock=new MovementClock();
    private record DelayedPose(long due,JsonObject json){}
    private final ArrayDeque<DelayedPose> qaPoses=new ArrayDeque<>();
    private boolean qaDelivering,qaMovementPassed,qaMousePassed;
    private long qaMovementStart,qaInputSequence,qaPoseAck;
    private net.minecraft.world.phys.Vec3 qaMovementOrigin;

    private boolean resized,companionEnabled,ultrakill,requestedUltrakill,wasAttached;
    private int capabilities;
    private double stamina=3;
    private long generation,transportGeneration;
    private long actionSequence;
    private int actionWeapon;
    private String lastAction="";
    private String abilityReason="";
    private boolean effectiveProfileWritten,capabilitiesReceived;
    private boolean testWorldStarted;
    private long qaWorldReadyAt;
    private volatile boolean testWorldPrepared,testWorldPreparing;
    private Boolean savedPauseOnLostFocus;
    private boolean hostFocused=true,hostPauseOwned;
    private int captureFps=60;
    private int savedWidth,savedHeight,savedFrameLimit;
    private int streamWidth=1920,streamHeight=1080;
    private boolean savedVsync;
    private Integer savedFov;
    private double zoomTarget=1,zoom=1;
    private long cameraTime;
    private float roll;
    private java.io.PrintWriter profile;
    private long renderTime,profileRows;
    private final ArrayDeque<String> edges=new ArrayDeque<>();
    private final Set<Integer> pressed=new HashSet<>();
    private double offhandWheel;
    public static boolean authoritative(){
        var i=instance;if(i==null||!i.ultrakill||i.ipc==null||!i.ipc.attached()||i.mc.player==null||!dev.nocontent.bridge.MovementOwnership.available(i.mc.player))return false;
        // Local world time and its server lease are frozen together. Retain a
        // fresh deadline so resuming has time to receive the first new pose.
        long now=System.nanoTime();if(i.mc.isPaused()&&i.mc.getSingleplayerServer()!=null)i.lastAuthority=now;
        return now-i.lastAuthority<500_000_000L;
    }
    public static boolean sliding(){return authoritative()&&instance.prediction.sliding();}
    public static Boolean remoteKey(long window,int key){var i=instance;return i!=null&&i.ipc!=null&&i.ipc.attached()&&window==i.mc.getWindow().getWindow()?i.pressed.contains(key):null;}
    public static boolean remoteInputAttached(){return instance!=null&&instance.ipc!=null&&instance.ipc.attached();}
    public static void applyServerPose(net.minecraft.client.player.LocalPlayer player){if(authoritative()){player.setPose((instance.prediction.ready()?instance.prediction.crouched():instance.serverCrouched)?net.minecraft.world.entity.Pose.CROUCHING:net.minecraft.world.entity.Pose.STANDING);player.setShiftKeyDown(instance.prediction.ready()?instance.prediction.crouched():instance.serverCrouched);}}
    public BridgeClient(){
        instance=this;network();PlayerShape.client(e->e==mc.player&&authoritative());UltrakillClientVisuals.register();
        if(Boolean.getBoolean("nocontent.profile"))try{
            profile=new java.io.PrintWriter(Files.newBufferedWriter(FMLPaths.GAMEDIR.get().resolve("nocontent-render-profile.csv")));
            profile.println("time_ns,frame_ns,capture_ns,attached,playing,width,height,heap_bytes,server_average_tick_ns,prediction_error_m,prediction_max_error_m,prediction_hard_corrections,pending_moves");
        }catch(java.io.IOException ignored){System.err.println("[NoContent] profiling unavailable");}
        String endpoint=System.getProperty("nocontent.endpoint");
        boolean explicitEndpoint=endpoint!=null&&!endpoint.isBlank();
        if(endpoint==null||endpoint.isBlank())endpoint=Path.of(System.getenv().getOrDefault("LOCALAPPDATA","."),"NoContent","minecraft","endpoint.json").toString();
        ipc=new LocalTransport(Path.of(endpoint),explicitEndpoint?null:FMLPaths.GAMEDIR.get().resolve("config/nocontent-bridge-endpoint.json"));
        MinecraftForge.EVENT_BUS.addListener(this::render);
        MinecraftForge.EVENT_BUS.addListener(this::beforeRender);
        MinecraftForge.EVENT_BUS.addListener((TickEvent.ClientTickEvent event)->{if(event.phase==TickEvent.Phase.START)processInput();});
        MinecraftForge.EVENT_BUS.addListener(this::tick);
        MinecraftForge.EVENT_BUS.addListener(this::camera);
        MinecraftForge.EVENT_BUS.addListener((RenderGuiEvent.Pre event)->{if(authoritative())event.setCanceled(true);});
        MinecraftForge.EVENT_BUS.addListener(UltrakillClientVisuals::hand);
        Runtime.getRuntime().addShutdownHook(new Thread(()->{ipc.close();if(profile!=null)profile.close();},"NoContent-cleanup"));
    }
    private void network(){
        Wire.listenClient(json->{
            try{receive(JsonParser.parseString(json).getAsJsonObject());}
            catch(RuntimeException invalid){ultrakill=false;capabilities=0;prediction.clear(mc.player);}
        });
    }
    private boolean serverChannel(){return mc.getConnection()!=null&&Wire.present(mc.getConnection().getConnection());}
    private void send(JsonObject message){if(serverChannel())Wire.toServer(new Wire(message.toString()));}
    private void receive(JsonObject j){
        String type=j.get("type").getAsString();
        // Isolated QA can deliberately delay authority while rendering real local
        // motion. Never enabled in distributed builds without an explicit JVM flag.
        if(type.equals("pose")&&Boolean.getBoolean("nocontent.predictionQa")&&!qaDelivering&&ultrakill&&qaMovementStart!=0){qaPoses.add(new DelayedPose(System.nanoTime()+125_000_000L,j));return;}

        if(type.equals("fx")){actionSequence=j.get("event").getAsLong();actionWeapon=j.get("weapon").getAsInt();lastAction=j.get("action").getAsString();UltrakillClientVisuals.action(lastAction);}
        if(type.equals("caps")||type.equals("revoke"))requestedUltrakill=false;
        if(type.equals("caps")){prediction.clear(mc.player);movementClock.clear();capabilitiesReceived=true;capabilities=j.get("mask").getAsInt();generation=j.get("generation").getAsLong();inputSequence=0;actionSequence=0;lastAction="";abilityReason=capabilities==0?"permission_required":"";ultrakill=false;}
        if(type.equals("pose")){
            if(mc.player==null||j.get("generation").getAsLong()!=generation)return;
            qaPoseAck=j.get("ack").getAsLong();
            boolean before=ultrakill;ultrakill=requestedUltrakill&&j.get("active").getAsBoolean()&&capabilitiesReceived&&(capabilities&Wire.MOVEMENT_PROFILE)!=0;stamina=j.get("stamina").getAsDouble();lastAuthority=System.nanoTime();
            if(ultrakill&&!before)for(int button=0;button<3;button++)((MouseAccess)mc.mouseHandler).ncPress(mc.getWindow().getWindow(),button,0,0);
            if(ultrakill){
                serverCrouched=j.get("crouch").getAsBoolean();applyServerPose(mc.player);
                double x=bounded(j,"x",3.1e7),y=bounded(j,"y",3.1e7),z=bounded(j,"z",3.1e7);
                if(j.has("motion_version")&&j.get("motion_version").getAsInt()>=1)prediction.authority(mc.player,j,capabilities,movementInput());
                else {prediction.clear(mc.player);mc.player.setPos(x,y,z);mc.player.setDeltaMovement(bounded(j,"vx",1000)/20,bounded(j,"vy",1000)/20,bounded(j,"vz",1000)/20);mc.player.setOnGround(j.get("ground").getAsBoolean());}
            }else prediction.clear(mc.player);
        }
        if(type.equals("revoke")){prediction.clear(mc.player);ultrakill=false;capabilities=0;capabilitiesReceived=false;abilityReason=j.get("reason").getAsString();if(abilityReason.length()>64)abilityReason="server_revoked";}
    }
    private static double bounded(JsonObject j,String field,double limit){double value=j.get(field).getAsDouble();if(!Double.isFinite(value)||Math.abs(value)>limit)throw new IllegalArgumentException(field);return value;}
    private void beforeRender(TickEvent.RenderTickEvent event){
        if(event.phase!=TickEvent.Phase.START)return;
        boolean attached=ipc.attached();
        if(!attached){if(wasAttached)release();wasAttached=false;return;}wasAttached=true;
        if(savedPauseOnLostFocus==null)savedPauseOnLostFocus=mc.options.pauseOnLostFocus;
        mc.options.pauseOnLostFocus=false;
        if(!resized){
            savedWidth=mc.getWindow().getWidth();savedHeight=mc.getWindow().getHeight();savedFrameLimit=mc.getWindow().getFramerateLimit();savedVsync=mc.options.enableVsync().get();
            mc.getWindow().setFramerateLimit(120);mc.getWindow().updateVsync(false);nextCapture=0;resized=true;
        }
        // The Java OpenGL context remains alive. Only its native window is hidden.
        if(!Boolean.getBoolean("nocontent.showRuntime"))GLFW.glfwHideWindow(mc.getWindow().getWindow());
        mc.setWindowActive(hostFocused);
        processInput();sendMovement();
        // Paused worlds need not produce TickEvent.ClientTickEvent. Menus still
        // render and receive input, so publish transitions on the render path.
        if(publishedScreen!=mc.screen||mc.isPaused()&&System.nanoTime()-lastStatePublished>=50_000_000L){UiInteractionQa.update(mc);publishState();}
        if(authoritative()&&prediction.ready()&&!mc.isPaused())prediction.preview(mc.player,movementInput(),capabilities);
        if(Boolean.getBoolean("nocontent.predictionQa")&&qaMovementStart!=0&&!qaMovementPassed&&mc.player!=null&&mc.player.position().distanceToSqr(qaMovementOrigin)>1e-6){
            if(qaPoseAck>=qaInputSequence)throw new IllegalStateException("prediction waited for server ack");
            qaMovementPassed=true;System.out.printf("[PREDICTION_QA] movement_before_authority=PASS response_ms=%.3f delayed_pose_ms=125 ack=%d input=%d%n",(System.nanoTime()-qaMovementStart)/1e6,qaPoseAck,qaInputSequence);
        }
        // Hidden GLFW windows may not dispatch a framebuffer resize callback.
        // Resize Minecraft's render target explicitly, independently of the OS window.
        if(mc.getWindow().getWidth()!=streamWidth||mc.getWindow().getHeight()!=streamHeight||mc.getMainRenderTarget().width!=streamWidth||mc.getMainRenderTarget().height!=streamHeight){
            mc.getWindow().setWidth(streamWidth);mc.getWindow().setHeight(streamHeight);mc.resizeDisplay();
            if(profile!=null)System.out.println("[NoContent] stream framebuffer="+mc.getMainRenderTarget().width+"x"+mc.getMainRenderTarget().height);
        }
    }
    private void processInput(){
        if(!ipc.attached())return;
        while(!qaPoses.isEmpty()&&qaPoses.peek().due<=System.nanoTime()){qaDelivering=true;try{receive(qaPoses.remove().json);}finally{qaDelivering=false;}}
        if(transportGeneration!=ipc.generation()){transportGeneration=ipc.generation();appliedInput=0;clearControls();}
        long ack=0;
        for(int n=0;n<256;n++){JsonObject command=ipc.poll();if(command==null)break;try{command(command);if(command.has("id"))ack=Math.max(ack,command.get("id").getAsLong());}catch(RuntimeException ignored){release();}}
        appliedInput=Math.max(appliedInput,ack);ipc.acknowledge(ack);
    }
    private void render(TickEvent.RenderTickEvent event){
        if(event.phase!=TickEvent.Phase.END)return;
        prediction.restore(mc.player);
        long started=System.nanoTime(),elapsed=renderTime==0?0:started-renderTime;renderTime=started;
        profile(elapsed,0);
        if(!ipc.attached())return;
        long now=System.nanoTime();if(now<nextCapture)return;
        long period=1_000_000_000L/captureFps;nextCapture+=period;if(nextCapture<=now)nextCapture=now+period;
        var target=mc.getMainRenderTarget();int width=target.width,height=target.height;
        if(width<1||height<1)return;
        if(width>1920||height>1080)return;
        int size=width*height*4;if(pixels==null||pixels.capacity()!=size){if(pixels!=null)MemoryUtil.memFree(pixels);pixels=MemoryUtil.memAlloc(size);}
        int previous=GL11.glGetInteger(GL11.GL_TEXTURE_BINDING_2D);GL11.glBindTexture(GL11.GL_TEXTURE_2D,target.getColorTextureId());GL11.glGetTexImage(GL11.GL_TEXTURE_2D,0,GL11.GL_RGBA,GL11.GL_UNSIGNED_BYTE,pixels);GL11.glBindTexture(GL11.GL_TEXTURE_2D,previous);
        int headerSize=ipc.renderFeedback()?20:12;
        byte[] frame=ipc.frameBuffer(size+headerSize);ByteBuffer header=ByteBuffer.wrap(frame).order(ByteOrder.BIG_ENDIAN);header.putInt(width).putInt(height).putInt((int)++frameSequence);if(headerSize==20)header.putLong(appliedInput);
        // OpenGL rows are bottom-up; normalize once before handing bytes to Vulkan/OpenGL NoContent.
        for(int y=0;y<height;y++){pixels.position((height-1-y)*width*4);pixels.get(frame,headerSize+y*width*4,width*4);}pixels.clear();if(headerSize==20)ipc.timedFrame(frame);else ipc.frame(frame);
        profile(0,System.nanoTime()-now);
    }
    private void profile(long frame,long capture){
        if(profile==null)return;var runtime=Runtime.getRuntime();var server=mc.getSingleplayerServer();var target=mc.getMainRenderTarget();
        profile.println(System.nanoTime()+","+frame+","+capture+","+ipc.attached()+","+(mc.player!=null)+","+target.width+","+target.height+","+(runtime.totalMemory()-runtime.freeMemory())+","+(server==null?0:server.getAverageTickTime()*1_000_000L)+","+prediction.error()+","+prediction.maxError()+","+prediction.hardCorrections()+","+prediction.pending());
        if(++profileRows%120==0)profile.flush();
    }
    private void command(JsonObject j){
        String kind=j.get("kind").getAsString(),value=j.get("value").getAsString();double a=bounded(j,"a",1e6),b=bounded(j,"b",1e6);long window=mc.getWindow().getWindow();
        switch(kind){
            case "key" -> {
                int key=Integer.parseInt(value),action=(int)a;if(key<0||key>348||action<0||action>2)return;
                if(Boolean.getBoolean("nocontent.predictionQa")&&key==GLFW.GLFW_KEY_W&&action==1&&prediction.ready()&&qaMovementStart==0){qaMovementStart=System.nanoTime();qaMovementOrigin=mc.player.position();qaInputSequence=inputSequence+1;}
                boolean offhandKey=key==GLFW.GLFW_KEY_Z&&authoritative()&&(mc.screen==null||mc.screen instanceof net.minecraft.client.gui.screens.inventory.InventoryScreen);
                if(offhandKey&&action==1&&!pressed.contains(key)){
                    offhandWheel=0;
                    if(mc.screen instanceof net.minecraft.client.gui.screens.inventory.InventoryScreen inventory){
                        var slot=inventory.getSlotUnderMouse();
                        if(slot!=null&&slot.container==mc.player.getInventory()&&slot.getContainerSlot()<36&&mc.player.containerMenu.getCarried().isEmpty())sendInventory("slot",slot.getContainerSlot());
                    }else sendInventory("slot",mc.player.getInventory().selected);
                }
                if(key==GLFW.GLFW_KEY_Z&&action==0)offhandWheel=0;
                boolean localWeaponKey=offhandKey||mc.screen==null&&((companionEnabled&&capabilities!=0&&key==GLFW.GLFW_KEY_V)||authoritative()&&(key==GLFW.GLFW_KEY_F||key==GLFW.GLFW_KEY_X||key==GLFW.GLFW_KEY_Q||key==GLFW.GLFW_KEY_R||key>=GLFW.GLFW_KEY_1&&key<=GLFW.GLFW_KEY_3));
                if(key==GLFW.GLFW_KEY_X&&action==1&&!pressed.contains(key)&&authoritative()&&mc.screen==null)sendAction("offhand",0);
                if(!localWeaponKey)mc.keyboardHandler.keyPress(window,key,0,action,(int)b);
                if(action==0)pressed.remove(key);else if(pressed.add(key)&&edges.size()<32){if(key==GLFW.GLFW_KEY_LEFT_SHIFT)edges.add("dash");if(key==GLFW.GLFW_KEY_SPACE)edges.add("jump");if(key==GLFW.GLFW_KEY_LEFT_CONTROL)edges.add("slide");}
            }
            case "mouse" -> {
                if(value.equals("relative")&&mc.screen!=null||value.equals("absolute")&&mc.screen==null)return;
                if(mc.screen!=null)((MouseAccess)mc.mouseHandler).ncMove(window,a*mc.getWindow().getScreenWidth(),b*mc.getWindow().getScreenHeight());
                else if(mc.player!=null){double sensitivity=mc.options.sensitivity().get()*.6+.2;double gain=sensitivity*sensitivity*sensitivity*8;float before=mc.player.getYRot();mc.player.turn(a*gain,b*gain*(mc.options.invertYMouse().get()?-1:1));if(Boolean.getBoolean("nocontent.predictionQa")&&!qaMousePassed&&a!=0){if(mc.player.getYRot()==before)throw new IllegalStateException("mouse did not turn immediately");qaMousePassed=true;System.out.println("[PREDICTION_QA] mouse_same_render_frame=PASS");}}
            }
            case "button" -> {if(!authoritative()||mc.screen!=null)((MouseAccess)mc.mouseHandler).ncPress(window,Integer.parseInt(value),(int)a,(int)b);}
            case "scroll" -> {
                if(authoritative()&&pressed.contains(GLFW.GLFW_KEY_Z)&&(mc.screen==null||mc.screen instanceof net.minecraft.client.gui.screens.inventory.InventoryScreen)){
                    offhandWheel=Math.max(-32,Math.min(32,offhandWheel+b));
                    // Native wheel deltas arrive as floats. A residual such as
                    // -1.49e-8 after .4+.4+.2 must not swallow the reverse notch.
                    int steps=(int)Math.copySign(Math.floor(Math.abs(offhandWheel)+1e-6),offhandWheel);
                    if(steps!=0){int bounded=Math.max(-8,Math.min(8,steps));offhandWheel-=steps;if(Math.abs(offhandWheel)<1e-6)offhandWheel=0;sendInventory("steps",-bounded);}
                }else if(!authoritative()||mc.screen!=null)((MouseAccess)mc.mouseHandler).ncScroll(window,a,b);
            }
            case "char" -> ((KeyboardAccess)mc.keyboardHandler).ncChar(window,(int)a,0);
            case "focus" -> {hostFocused=a!=0;if(!hostFocused){clearControls();if(mc.level!=null&&mc.screen==null){mc.pauseGame(false);hostPauseOwned=true;}}else if(hostPauseOwned){if(mc.screen instanceof PauseScreen)mc.setScreen(null);hostPauseOwned=false;}}
            case "connect" -> {if(value.length()>255||value.isBlank())return;release();ServerData server=new ServerData("NoContent",value,false);ConnectScreen.startConnecting(new TitleScreen(),mc,ServerAddress.parseString(value),server,false);}
            case "disconnect" -> {release();if(mc.level!=null)mc.level.disconnect();mc.clearLevel();mc.setScreen(new TitleScreen());}
            case "companion" -> {companionEnabled=a!=0;if(companionEnabled){JsonObject hello=new JsonObject();hello.addProperty("type","hello");hello.addProperty("movement_protocol",2);send(hello);}else mode(false);}
            case "ultrakill" -> mode(a!=0);
            case "attack" -> sendAction(value,(int)a);
            case "zoom" -> {if(a>=.4&&a<=1){if(a<1&&savedFov==null)savedFov=mc.options.fov().get();zoomTarget=a;}}
            case "video" -> {if(Set.of("640x360","960x540","1280x720","1600x900","1920x1080").contains(value)&&(a==15||a==20||a==30||a==60)){String[] size=value.split("x");streamWidth=Integer.parseInt(size[0]);streamHeight=Integer.parseInt(size[1]);captureFps=(int)a;nextCapture=0;}}
            default -> { }
        }
    }
    private void sendAction(String action,int weapon){
        JsonObject j=new JsonObject();j.addProperty("type","action");j.addProperty("generation",generation);j.addProperty("sequence",++inputSequence);j.addProperty("action",action);j.addProperty("weapon",weapon);
        if(mc.player!=null){j.addProperty("yaw",mc.player.getYRot());j.addProperty("pitch",mc.player.getXRot());}send(j);
    }
    private void sendInventory(String field,int value){
        JsonObject j=new JsonObject();j.addProperty("type","inventory");j.addProperty("generation",generation);j.addProperty("sequence",++inputSequence);j.addProperty(field,value);send(j);
    }
    private void mode(boolean value){
        requestedUltrakill=value&&companionEnabled;
        if(!value&&!capabilitiesReceived){ultrakill=false;return;}
        if(!value&&prediction.ready()&&Boolean.getBoolean("nocontent.mechanicsQa"))System.out.printf(java.util.Locale.ROOT,"[MECHANICS_QA] active_max_reconciliation_m=%.6f hard_corrections=%d%n",prediction.maxError(),prediction.hardCorrections());
        JsonObject j=new JsonObject();j.addProperty("type","mode");j.addProperty("generation",generation);j.addProperty("active",requestedUltrakill);send(j);
        if(!value){ultrakill=false;prediction.clear(mc.player);movementClock.clear();qaPoses.clear();}
    }
    private void clearControls(){
        mode(false);for(int key:pressed)mc.keyboardHandler.keyPress(mc.getWindow().getWindow(),key,0,0,0);pressed.clear();edges.clear();
        for(int i=0;i<3;i++)((MouseAccess)mc.mouseHandler).ncPress(mc.getWindow().getWindow(),i,0,0);
        ultrakill=false;offhandWheel=0;prediction.clear(mc.player);qaPoses.clear();movementClock.clear();
    }
    private void release(){clearControls();if(savedFov!=null){mc.options.fov().set(savedFov);savedFov=null;}zoom=zoomTarget=1;if(savedPauseOnLostFocus!=null){mc.options.pauseOnLostFocus=savedPauseOnLostFocus;savedPauseOnLostFocus=null;}if(resized){mc.getWindow().setWidth(savedWidth);mc.getWindow().setHeight(savedHeight);mc.resizeDisplay();mc.getWindow().setFramerateLimit(savedFrameLimit);mc.getWindow().updateVsync(savedVsync);resized=false;}GLFW.glfwShowWindow(mc.getWindow().getWindow());}
    private void camera(ViewportEvent.ComputeCameraAngles event){
        long now=System.nanoTime();double dt=cameraTime==0?0:Math.min(.05,(now-cameraTime)/1e9);cameraTime=now;
        boolean active=authoritative()&&mc.screen==null;int side=(mc.options.keyRight.isDown()?1:0)-(mc.options.keyLeft.isDown()?1:0);
        float target=active?side*(mc.options.keyUp.isDown()?3f:4.5f):0;roll+=(target-roll)*(float)(1-Math.exp(-22*dt));if(ipc.attached())event.setRoll(event.getRoll()+roll);
        if(!active)zoomTarget=1;zoom+=(zoomTarget-zoom)*(1-Math.exp(-18*dt));
        if(savedFov!=null){mc.options.fov().set((int)Math.round(savedFov*zoom));if(zoomTarget==1&&Math.abs(zoom-1)<.001){mc.options.fov().set(savedFov);savedFov=null;}}
    }
    private void sendMovement(){
        // An integrated pause freezes world time. Do not manufacture queued
        // simulation frames while its GUI continues to render and receive input.
        if(mc.isPaused()){movementClock.clear();edges.clear();return;}
        if(!ipc.attached()||!authoritative()){edges.clear();return;}
        long scheduledAt=movementClock.poll(System.nanoTime());if(scheduledAt==Long.MIN_VALUE)return;
        JsonObject input=movementInput();input.addProperty("type","input");input.addProperty("generation",generation);input.addProperty("sequence",++inputSequence);
        prediction.commit(mc.player,input,capabilities,scheduledAt);edges.clear();send(input);
        if(prediction.ready())stamina=prediction.stamina();
    }
    private JsonObject movementInput(){
        boolean controls=mc.screen==null&&hostFocused;
        JsonObject input=new JsonObject();
        input.addProperty("forward",controls?(mc.options.keyUp.isDown()?1:0)-(mc.options.keyDown.isDown()?1:0):0);
        input.addProperty("side",controls?(mc.options.keyRight.isDown()?1:0)-(mc.options.keyLeft.isDown()?1:0):0);
        input.addProperty("crouch",controls&&pressed.contains(GLFW.GLFW_KEY_LEFT_CONTROL));
        input.addProperty("yaw",mc.player==null?0:mc.player.getYRot());input.addProperty("pitch",mc.player==null?0:mc.player.getXRot());
        JsonArray actions=new JsonArray();if(controls)for(String edge:edges)actions.add(edge);input.add("edges",actions);return input;
    }
    private void tick(TickEvent.ClientTickEvent event){
        if(event.phase!=TickEvent.Phase.END)return;
        UiInteractionQa.update(mc);
        if(Boolean.getBoolean("nocontent.worldQa")&&testWorldPrepared&&mc.level!=null){
            if(qaWorldReadyAt==0)qaWorldReadyAt=System.nanoTime();
            int exit=Integer.getInteger("nocontent.qaExitSeconds",0);
            if(exit>0&&exit<=300&&System.nanoTime()-qaWorldReadyAt>exit*1_000_000_000L){System.out.println("[NoContent QA] production_world=PASS framebuffer="+mc.getMainRenderTarget().width+"x"+mc.getMainRenderTarget().height);mc.stop();}
        }
        if(Boolean.getBoolean("nocontent.mechanicsQa")&&mc.player!=null&&mc.player.isDeadOrDying()&&mc.screen instanceof DeathScreen){mc.player.respawn();mc.setScreen(null);testWorldPrepared=false;testWorldPreparing=false;return;}
        if(Boolean.getBoolean("nocontent.worldQa")&&!testWorldPrepared&&!testWorldPreparing&&mc.player!=null&&mc.player.isAlive()&&mc.getSingleplayerServer()!=null){
            // Only an isolated development world: exercise real server collision,
            // not a spawn point buried inside winterF's generated snow/ice.
            testWorldPreparing=true;var server=mc.getSingleplayerServer();var id=mc.player.getUUID();
            server.execute(()->{var p=server.getPlayerList().getPlayer(id);if(p==null){testWorldPreparing=false;return;}var level=p.serverLevel();
                for(int x=-8;x<=8;x++)for(int z=-8;z<=64;z++){
                    level.setBlock(new net.minecraft.core.BlockPos(x,150,z),net.minecraft.world.level.block.Blocks.STONE.defaultBlockState(),3);
                    for(int y=151;y<=155;y++)level.setBlock(new net.minecraft.core.BlockPos(x,y,z),net.minecraft.world.level.block.Blocks.AIR.defaultBlockState(),3);
                }
                // Keep long-jump QA inside its own collision platform so a
                // later renderer run cannot inherit a fall/DeathScreen.
                for(int y=151;y<=157;y++){
                    for(int z=-8;z<=64;z++){level.setBlock(new net.minecraft.core.BlockPos(-8,y,z),net.minecraft.world.level.block.Blocks.STONE.defaultBlockState(),3);level.setBlock(new net.minecraft.core.BlockPos(8,y,z),net.minecraft.world.level.block.Blocks.STONE.defaultBlockState(),3);}
                    for(int x=-8;x<=8;x++)level.setBlock(new net.minecraft.core.BlockPos(x,y,64),net.minecraft.world.level.block.Blocks.STONE.defaultBlockState(),3);
                }
                p.connection.teleport(.5,151,.5,0,0);p.setDeltaMovement(net.minecraft.world.phys.Vec3.ZERO);
                if(Boolean.getBoolean("nocontent.mechanicsQa"))p.setItemInHand(net.minecraft.world.InteractionHand.OFF_HAND,new net.minecraft.world.item.ItemStack(net.minecraft.world.item.Items.COBBLESTONE,64));
                if(Boolean.getBoolean("nocontent.offhandQa")){
                    var inventory=p.getInventory();inventory.clearContent();inventory.selected=0;
                    inventory.setItem(0,new net.minecraft.world.item.ItemStack(net.minecraft.world.item.Items.DIRT,12));
                    var pick=new net.minecraft.world.item.ItemStack(net.minecraft.world.item.Items.DIAMOND_PICKAXE);pick.setDamageValue(17);inventory.setItem(9,pick);
                    inventory.setItem(35,new net.minecraft.world.item.ItemStack(net.minecraft.world.item.Items.OAK_LOG,8));
                    p.setItemInHand(net.minecraft.world.InteractionHand.OFF_HAND,new net.minecraft.world.item.ItemStack(net.minecraft.world.item.Items.TORCH,7));
                    p.inventoryMenu.broadcastChanges();
                }
                if(Boolean.getBoolean("nocontent.ownerQa")){
                    if(server.getWorldData().getAllowCommands()||p.hasPermissions(2))throw new IllegalStateException("Owner QA requires cheats and operator commands disabled");
                    System.out.println("[NoContent QA] singleplayer_owner cheats=false operator=false");
                }
                testWorldPrepared=true;
                System.out.println("[NoContent QA] isolated server collision platform prepared");
            });
        }
        if(Boolean.getBoolean("nocontent.worldQa")&&!testWorldStarted&&mc.screen instanceof TitleScreen&&mc.getOverlay()==null){
            testWorldStarted=true;
            // A QA run owns its own world. Reopening an old experimental pack world
            // can stop at BackupConfirmScreen before the input test even begins.
            String id=System.getProperty("nocontent.qaWorld","nocontent-bridge-qa-"+System.currentTimeMillis());
            if(Files.exists(FMLPaths.GAMEDIR.get().resolve("saves").resolve(id)))mc.createWorldOpenFlows().loadLevel(new TitleScreen(),id);
            else{
                boolean ownerQa=Boolean.getBoolean("nocontent.ownerQa");
                var settings=new net.minecraft.world.level.LevelSettings("NoContent bridge QA",ownerQa?net.minecraft.world.level.GameType.SURVIVAL:net.minecraft.world.level.GameType.CREATIVE,false,net.minecraft.world.Difficulty.PEACEFUL,!ownerQa,new net.minecraft.world.level.GameRules(),net.minecraft.world.level.WorldDataConfiguration.DEFAULT);
                mc.createWorldOpenFlows().createFreshLevel(id,settings,new net.minecraft.world.level.levelgen.WorldOptions(42018L,false,false),registry->registry.registryOrThrow(net.minecraft.core.registries.Registries.WORLD_PRESET).getHolderOrThrow(net.minecraft.world.level.levelgen.presets.WorldPresets.FLAT).value().createWorldDimensions());
            }
        }
        if(!effectiveProfileWritten){
            effectiveProfileWritten=true;
            try{var root=new JsonObject();root.addProperty("minecraft",LocalTransport.version("minecraft"));root.addProperty("loader","forge");root.addProperty("loaderVersion",LocalTransport.version("forge"));root.addProperty("status","client_tick_after_loader");var mods=new JsonArray();
                for(var mod:ModList.get().getMods()){var item=new JsonObject();item.addProperty("id",mod.getModId());item.addProperty("version",mod.getVersion().toString());item.addProperty("origin",mod.getOwningFile().getFile().getFilePath().toString());mods.add(item);}root.add("selected_mods",mods);
                Files.writeString(FMLPaths.GAMEDIR.get().resolve("nocontent-effective-mods.json"),new GsonBuilder().setPrettyPrinting().create().toJson(root));
            }catch(Exception ignored){System.err.println("[NoContent] effective profile export failed");}
        }
        publishState();
    }
    private void publishState(){
        if(!ipc.attached())return;
        publishedScreen=mc.screen;lastStatePublished=System.nanoTime();
        if(ultrakill&&!authoritative()){mode(false);abilityReason="authority_timeout";}
        if(mc.player==null){capabilities=0;ultrakill=false;capabilitiesReceived=false;abilityReason="";}
        sendMovement();
        JsonObject state=new JsonObject();state.addProperty("sequence",++sequence);state.addProperty("playing",mc.player!=null&&mc.level!=null);state.addProperty("screen",mc.screen!=null);state.addProperty("screen_id",mc.screen==null?"":mc.screen.getClass().getName());state.addProperty("companion",capabilitiesReceived&&companionEnabled);state.addProperty("capabilities",capabilities);state.addProperty("ultrakill",authoritative());state.addProperty("stamina",stamina);
        state.addProperty("action_sequence",actionSequence);state.addProperty("action_weapon",actionWeapon);state.addProperty("action",lastAction);
        state.addProperty("ability_reason",abilityReason);state.addProperty("offhand",mc.player!=null&&!mc.player.getOffhandItem().isEmpty());
        var p=mc.player;state.addProperty("eye_height",p==null?1.62:p.getEyeHeight());state.addProperty("ground",p!=null&&p.onGround());state.addProperty("dimension",mc.level==null?"":mc.level.dimension().location().toString());
        state.addProperty("x",p==null?0:p.getX());state.addProperty("y",p==null?0:p.getY());state.addProperty("z",p==null?0:p.getZ());state.addProperty("yaw",p==null?0:p.getYRot());state.addProperty("pitch",p==null?0:p.getXRot());state.addProperty("vx",p==null?0:p.getDeltaMovement().x*20);state.addProperty("vy",p==null?0:p.getDeltaMovement().y*20);state.addProperty("vz",p==null?0:p.getDeltaMovement().z*20);state.addProperty("health",p==null?20:p.getHealth());ipc.state(state);
    }
}
