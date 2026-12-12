package dev.nocontent.bridge.server;

import com.google.gson.*;
import dev.nocontent.bridge.Wire;
import dev.nocontent.bridge.MovementModel;
import dev.nocontent.bridge.MovementFrames;
import dev.nocontent.bridge.PlayerShape;
import net.minecraft.world.InteractionHand;
import net.minecraft.commands.Commands;
import net.minecraft.commands.arguments.EntityArgument;
import net.minecraft.core.BlockPos;
import net.minecraft.network.chat.Component;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.world.entity.*;
import net.minecraft.world.entity.projectile.Projectile;
import net.minecraft.world.level.ClipContext;
import net.minecraft.world.phys.*;
import net.minecraft.sounds.*;
import net.minecraft.core.particles.ParticleTypes;
import net.minecraftforge.eventbus.api.IEventBus;
import net.minecraftforge.fml.ModContainer;
import net.minecraftforge.fml.common.Mod;
import net.minecraftforge.fml.config.ModConfig;
import net.minecraftforge.common.*;
import net.minecraftforge.event.*;
import net.minecraftforge.event.entity.living.LivingFallEvent;
import net.minecraftforge.event.entity.player.PlayerEvent;
import net.minecraftforge.event.TickEvent;

import net.minecraftforge.event.entity.ProjectileImpactEvent;
import net.minecraftforge.network.*;
import net.minecraftforge.fml.ModLoadingContext;
import java.util.*;

@Mod("nc_bridge_companion")
public final class Companion {
    private static final Map<UUID,Control> sessions=new HashMap<>();
    private static final Set<UUID> granted=new HashSet<>();
    private static final Set<UUID> denied=new HashSet<>();
    // Permissions and transport generations are independent of gameplay budgets.
    private static final Map<UUID,Limits> limits=new HashMap<>();
    private static final class Limits {
        final long[] fireReady={0,0,0};long railReady,punchReady,updatedTick;
        double stamina=3;int wallJumps=3;
        void resume(long tick){stamina=Math.min(3,stamina+Math.max(0,tick-updatedTick)*.035);updatedTick=tick;}
    }
    private static long nextGeneration;
    private static java.io.PrintWriter profile;
    private static java.io.PrintWriter serverProfile;
    private static final ForgeConfigSpec SPEC;
    private static final ForgeConfigSpec.BooleanValue ENABLED,EVERYONE,PVP,SINGLEPLAYER_OWNER;
    private static final ForgeConfigSpec.IntValue MASK;
    static {
        var b=new ForgeConfigSpec.Builder();
        ENABLED=b.comment("Master switch. Runtime revocation is also available through /ncbridge revoke.").define("enabled",true);
        EVERYONE=b.comment("False: operator /ncbridge allow <player> is required for each server run.").define("allowEveryone",false);
        SINGLEPLAYER_OWNER=b.comment("Allow the owner of an integrated singleplayer server without cheats or commands. Never grants access to dedicated-server players or LAN guests.").define("singleplayerOwner",true);
        PVP=b.define("allowUltrakillPvp",false);
        MASK=b.comment("dash=1 slide=2 walljump=4 slam=8 weapons=16 parry=32; movement profile=64 is required to enter this controller").defineInRange("capabilities",127,0,127);
        SPEC=b.build();
    }
    private static final class Control extends MovementModel.State {
        long generation,sequence,lastInputTick,burstTick;
        int burst,inputBurst;
        long inputWindow;
        boolean active,framedMovement;
        float aimYaw,aimPitch;
        final MovementFrames.Queue frames=new MovementFrames.Queue();
        final Limits limits;
        Control(Limits shared){limits=shared;}
        long chargeStart=-1,parryUntil;
        int chargeWeapon;
        boolean parryUsed;
        long effectSequence,lastVisualTick=Long.MIN_VALUE,offhandReady;
        final BlockInteractions.PunchProgress blockPunch=new BlockInteractions.PunchProgress();
        final OffhandSelection offhandSelection=new OffhandSelection();
        Vec3 expectedPosition;
        final ArrayList<Shot> shots=new ArrayList<>();
        final ArrayList<WeaponVisuals.Effect> visuals=new ArrayList<>();
    }
    private static final class Shot {
        Vec3 position,velocity;int life;boolean boosted,core;
        final WeaponVisuals.Effect visual;
        UUID responsible;
        Shot(ServerPlayer owner,Vec3 p,Vec3 v,int ticks,boolean grenade){position=p;velocity=v;life=ticks;core=grenade;responsible=owner.getUUID();visual=WeaponVisuals.projectile(owner,p,v,ticks,grenade);}
    }
    public Companion(){
        PlayerShape.server(e->e instanceof ServerPlayer p&&ownsMovement(p));
        ModLoadingContext.get().registerConfig(ModConfig.Type.SERVER,SPEC,"nocontent-bridge-server.toml");
        network();
        MinecraftForge.EVENT_BUS.addListener(this::tick);
        MinecraftForge.EVENT_BUS.addListener(this::fall);
        
        MinecraftForge.EVENT_BUS.addListener(this::projectileImpact);
        BloodHealing.register();
        MinecraftForge.EVENT_BUS.addListener(this::commands);
        MinecraftForge.EVENT_BUS.addListener((PlayerEvent.PlayerLoggedOutEvent e)->{clearEffects(sessions.remove(e.getEntity().getUUID()));granted.remove(e.getEntity().getUUID());denied.remove(e.getEntity().getUUID());limits.remove(e.getEntity().getUUID());});
        MinecraftForge.EVENT_BUS.addListener((PlayerEvent.PlayerRespawnEvent e)->{if(e.getEntity() instanceof ServerPlayer p)revoke(p,"respawn");});
        MinecraftForge.EVENT_BUS.addListener((PlayerEvent.PlayerChangedDimensionEvent e)->{if(e.getEntity() instanceof ServerPlayer p)revoke(p,"dimension_changed");});
        MinecraftForge.EVENT_BUS.addListener((net.minecraftforge.event.server.ServerStoppedEvent e)->{sessions.values().forEach(Companion::clearEffects);sessions.clear();granted.clear();denied.clear();limits.clear();if(profile!=null){profile.close();profile=null;}if(serverProfile!=null){serverProfile.close();serverProfile=null;}});
        MinecraftForge.EVENT_BUS.addListener((TickEvent.ServerTickEvent e)->{
            if(e.phase!=TickEvent.Phase.END||!Boolean.getBoolean("nocontent.profile"))return;var server=net.minecraftforge.server.ServerLifecycleHooks.getCurrentServer();if(server==null)return;
            if(serverProfile==null)try{serverProfile=new java.io.PrintWriter(java.nio.file.Files.newBufferedWriter(net.minecraftforge.fml.loading.FMLPaths.GAMEDIR.get().resolve("nocontent-server-profile.csv")));serverProfile.println("time_ns,tick,elapsed_ns,active_players,projectiles");}catch(java.io.IOException ignored){}
            if(serverProfile!=null){int tick=server.getTickCount();serverProfile.println(System.nanoTime()+","+tick+","+server.tickTimes[tick%100]+","+sessions.values().stream().filter(c->c.active).count()+","+sessions.values().stream().mapToInt(c->c.shots.size()).sum());if(tick%100==0)serverProfile.flush();}
        });
    }
    private void network(){
        Wire.listenServer((player,json)->{
            try{handle(player,JsonParser.parseString(json).getAsJsonObject());}
            catch(RuntimeException invalid){revoke(player,"invalid_request");}
        });
    }
    public static boolean ownsMovement(ServerPlayer player){
        var c=sessions.get(player.getUUID());return c!=null&&c.active&&allowed(player)&&safeState(player)&&player.serverLevel().getGameTime()-c.lastInputTick<=10;
    }
    public static void applyPose(ServerPlayer p){var c=sessions.get(p.getUUID());if(c!=null){p.setShiftKeyDown(c.low);p.setPose(c.low?Pose.CROUCHING:Pose.STANDING);}}
    private static void releasePose(ServerPlayer p){
        var box=p.getBoundingBox();boolean room=p.level().noCollision(p,new AABB(box.minX,box.minY,box.minZ,box.maxX,box.minY+1.8,box.maxZ));
        p.setShiftKeyDown(false);p.setPose(room?Pose.STANDING:Pose.SWIMMING);p.refreshDimensions();
    }
    private static boolean allowed(ServerPlayer p){
        if(!ENABLED.get()||denied.contains(p.getUUID()))return false;
        return EVERYONE.get()||granted.contains(p.getUUID())||
            SINGLEPLAYER_OWNER.get()&&!p.server.isDedicatedServer()&&p.server.isSingleplayerOwner(p.getGameProfile());
    }
    private static boolean safeState(ServerPlayer p){return dev.nocontent.bridge.MovementOwnership.available(p)&& p.isAlive()&&!p.isPassenger()&&!p.isSpectator()&&!p.isInWaterOrBubble()&&!p.isInLava()&&!p.isFallFlying()&&!p.isChangingDimension();}
    private static void send(ServerPlayer p,JsonObject j){if(Wire.present(p.connection.connection))Wire.toPlayer(p,new Wire(j.toString()));}
    private static JsonObject message(String type){var j=new JsonObject();j.addProperty("type",type);return j;}
    private static void revoke(ServerPlayer p,String reason){
        if(Boolean.getBoolean("nocontent.worldQa"))System.out.println("[NoContent QA] controller revoked: "+reason);
        var c=sessions.remove(p.getUUID());clearEffects(c);if(c!=null&&c.active){stopPrivilegedMotion(p);releasePose(p);p.connection.teleport(p.getX(),p.getY(),p.getZ(),p.getYRot(),p.getXRot());}
        var j=message("revoke");j.addProperty("reason",reason);send(p,j);
    }
    private void commands(RegisterCommandsEvent e){
        e.getDispatcher().register(Commands.literal("ncbridge").requires(s->s.hasPermission(2))
            .then(Commands.literal("allow").then(Commands.argument("player",EntityArgument.player()).executes(c->{var p=EntityArgument.getPlayer(c,"player");denied.remove(p.getUUID());granted.add(p.getUUID());c.getSource().sendSuccess(()->Component.literal("NoContent capabilities allowed for "+p.getScoreboardName()),true);return 1;})))
            .then(Commands.literal("revoke").then(Commands.argument("player",EntityArgument.player()).executes(c->{var p=EntityArgument.getPlayer(c,"player");granted.remove(p.getUUID());denied.add(p.getUUID());revoke(p,"admin_revoked");return 1;}))));
    }
    private static double number(JsonObject j,String name,double min,double max){double n=j.get(name).getAsDouble();if(!Double.isFinite(n)||n<min||n>max)throw new IllegalArgumentException(name);return n;}
    static void handle(ServerPlayer p,JsonObject j){
        String type=j.get("type").getAsString();long tick=p.serverLevel().getGameTime();
        var c=sessions.get(p.getUUID());
        if(c==null){c=new Control(limits.computeIfAbsent(p.getUUID(),id->new Limits()));c.generation=++nextGeneration;sessions.put(p.getUUID(),c);}
        // Input may legitimately arrive in a batch after a slow server tick.
        // It only updates bounded held controls/edges; combat keeps its strict
        // per-tick budget and authoritative cooldowns.
        if(type.equals("input")){
            long now=System.nanoTime();if(now-c.inputWindow>=1_000_000_000L){c.inputWindow=now;c.inputBurst=0;}
            if(++c.inputBurst>64){revoke(p,"input_rate_limit");return;}
        }else{
            if(c.burstTick!=tick){c.burstTick=tick;c.burst=0;}if(++c.burst>8){revoke(p,"rate_limit");return;}
        }
        if(type.equals("hello")){
            int burst=c.burst;long burstTick=c.burstTick;
            if(c.active)revoke(p,"renegotiation");
            c=new Control(limits.computeIfAbsent(p.getUUID(),id->new Limits()));c.limits.resume(p.server.getTickCount());c.generation=++nextGeneration;c.burst=burst;c.burstTick=burstTick;sessions.put(p.getUUID(),c);
            c.framedMovement=j.has("movement_protocol")&&j.get("movement_protocol").getAsInt()==2;
            var caps=message("caps");caps.addProperty("movement_protocol",c.framedMovement?2:1);caps.addProperty("mask",allowed(p)?MASK.get():0);caps.addProperty("generation",c.generation);send(p,caps);return;
        }
        if(!j.has("generation")||j.get("generation").getAsLong()!=c.generation){revoke(p,"session_generation");return;}
        if(type.equals("mode")){
            boolean active=j.get("active").getAsBoolean();
            if(active&&!dev.nocontent.bridge.MovementOwnership.available(p)){revoke(p,"external_movement_owner");return;}
            if(active&&(!allowed(p)||!safeState(p)||(MASK.get()&Wire.MOVEMENT_PROFILE)==0)){revoke(p,"permission_or_state_denied");return;}
            if(!active&&c.active){stopPrivilegedMotion(p);c.active=false;releasePose(p);}
            if(active&&!c.active){p.fallDistance=0;c.limits.resume(p.server.getTickCount());c.wallJumps=p.onGround()?3:c.limits.wallJumps;}c.active=active;c.lastInputTick=tick;c.yaw=p.getYRot();c.pitch=p.getXRot();c.vx=p.getDeltaMovement().x*20;c.vy=p.getDeltaMovement().y*20;c.vz=p.getDeltaMovement().z*20;
            c.expectedPosition=p.position();c.aimYaw=p.getYRot();c.aimPitch=p.getXRot();
            c.edges.clear();c.frames.reset(tick,c.sequence);clearEffects(c);p.connection.teleport(p.getX(),p.getY(),p.getZ(),p.getYRot(),p.getXRot());pose(p,c);return;
        }
        if(!ownsMovement(p))return;
        long seq=j.get("sequence").getAsLong();if(seq<=c.sequence)return;if(seq-c.sequence>1024){revoke(p,"sequence_window");return;}c.sequence=seq;
        if(type.equals("input")){
            var input=MovementFrames.Input.read(j);c.lastInputTick=tick;c.aimYaw=input.yaw();c.aimPitch=input.pitch();
            if(c.framedMovement){if(!c.frames.offer(input)){revoke(p,"movement_queue_budget");return;}}
            else {if(c.edges.size()+input.edges().size()>32){revoke(p,"edge_budget");return;}input.apply(c);}
        }else if(type.equals("inventory")){
            if(j.has("slot")){double slot=number(j,"slot",0,35);if(slot==Math.rint(slot))c.offhandSelection.select(p,(int)slot);}
            else if(j.has("steps")){double steps=number(j,"steps",-8,8);if(steps==Math.rint(steps))c.offhandSelection.cycle(p,(int)steps);}
        }else if(type.equals("action")){if(j.has("yaw")&&j.has("pitch")){c.aimYaw=(float)number(j,"yaw",-1e8,1e8);c.aimPitch=(float)number(j,"pitch",-90,90);}if(c.framedMovement){p.setYRot(c.aimYaw);p.setXRot(c.aimPitch);}action(p,c,j.get("action").getAsString(),(int)number(j,"weapon",0,3));}
    }
    private void tick(TickEvent.PlayerTickEvent event){
        if(event.phase!=TickEvent.Phase.END)return;
        if(event.player instanceof ServerPlayer p)step(p);
    }
    public static void projectileTick(Projectile shot){if(!shot.level().isClientSide)parryWorld(shot,true);}
    private void projectileImpact(ProjectileImpactEvent event){if(!event.getProjectile().level().isClientSide&&parryWorld(event.getProjectile(),false))event.setCanceled(true);}
    private static boolean parryWorld(Projectile shot,boolean swept){
        if(!(shot.level() instanceof net.minecraft.server.level.ServerLevel level)||!WorldProjectileParry.eligible(shot))return false;
        for(var entry:sessions.entrySet()){
            var c=entry.getValue();if(c.parryUsed||c.parryUntil<=0||level.getServer().getTickCount()>c.parryUntil)continue;
            var p=level.getServer().getPlayerList().getPlayer(entry.getKey());
            if(p!=null&&p.level()==level&&ownsMovement(p)&&(MASK.get()&Wire.PARRY)!=0&&WorldProjectileParry.reflect(p,shot,swept)){c.parryUsed=true;return true;}
        }return false;
    }
    private void fall(LivingFallEvent event){
        // Keep Minecraft's collision/landing bookkeeping, but only this controller
        // owns fall protection. Other damage and vanilla players are unaffected.
        if(event.getEntity() instanceof ServerPlayer p&&ownsMovement(p))event.setCanceled(true);
    }
    static void step(ServerPlayer p){
        if(!Boolean.getBoolean("nocontent.profile")){stepController(p);return;}
        long started=System.nanoTime();try{stepController(p);}finally{
            long elapsed=System.nanoTime()-started;
            if(profile==null)try{profile=new java.io.PrintWriter(java.nio.file.Files.newBufferedWriter(net.minecraftforge.fml.loading.FMLPaths.GAMEDIR.get().resolve("nocontent-companion-profile.csv")));profile.println("tick,elapsed_ns,active,sessions,projectiles");}catch(java.io.IOException ignored){}
            if(profile!=null){var c=sessions.get(p.getUUID());profile.println(p.serverLevel().getGameTime()+","+elapsed+","+(c!=null&&c.active)+","+sessions.size()+","+(c==null?0:c.shots.size()));if(p.tickCount%100==0)profile.flush();}
        }
    }
    private static void stepController(ServerPlayer p){
        var c=sessions.get(p.getUUID());if(c==null||!c.active)return;
        if(!ownsMovement(p)){revoke(p,"lease_or_state_changed");return;}
        if(c.expectedPosition!=null&&p.position().distanceToSqr(c.expectedPosition)>1e-6){revoke(p,"external_teleport_or_movement");return;}
        if(!p.serverLevel().hasChunksAt(p.getBlockX()-3,p.getBlockZ()-3,p.getBlockX()+3,p.getBlockZ()+3)){revoke(p,"unloaded_chunk");return;}
        if(c.framedMovement){
            c.frames.beginTick(p.serverLevel().getGameTime());
            // At most two individually colliding moves can catch up after jitter.
            // Credits grow by server ticks, never by the number of received packets.
            for(int count=0;count<2;count++){
                var input=c.frames.poll();if(input==null)break;
                input.apply(c);moveOnce(p,c,c.frames.step()+1);c.frames.applied(input);
            }
        }else moveOnce(p,c,p.serverLevel().getGameTime());
        long visualTick=p.serverLevel().getGameTime();
        if(c.lastVisualTick!=visualTick){c.lastVisualTick=visualTick;MovementVisuals.movement(p,c.slide,c.dash>0,new Vec3(c.vx,c.vy,c.vz));}
        projectiles(p,c);pose(p,c);
    }
    private static void moveOnce(ServerPlayer p,Control c,long motionTick){
        c.stamina=c.limits.stamina;c.grounded=p.onGround();c.low=p.getPose()==Pose.CROUCHING;
        p.setYRot(c.yaw);p.setXRot(c.pitch);
        int jumpsBefore=c.wallJumps;
        var result=MovementModel.step(c,MASK.get(),motionTick,.05,new MovementModel.EntityBody(p));
        if(c.wallJumps<jumpsBefore)MovementVisuals.wallJump(p);
        Vec3 moved=result.delta();c.limits.stamina=c.stamina;c.expectedPosition=p.position();
        p.setDeltaMovement(c.vx/20,c.vy/20,c.vz/20);p.connection.resetPosition();p.serverLevel().getChunkSource().move(p);
        p.doCheckFallDamage(moved.x,moved.y,moved.z,p.onGround());p.checkMovementStatistics(moved.x,moved.y,moved.z);
        c.limits.updatedTick=p.server.getTickCount();c.limits.wallJumps=c.wallJumps;
    }
    private static void pose(ServerPlayer p,Control c){
        var j=message("pose");j.addProperty("generation",c.generation);j.addProperty("ack",c.framedMovement?c.frames.ack():c.sequence);j.addProperty("active",c.active);j.addProperty("stamina",c.limits.stamina);j.addProperty("x",p.getX());j.addProperty("y",p.getY());j.addProperty("z",p.getZ());j.addProperty("vx",c.vx);j.addProperty("vy",c.vy);j.addProperty("vz",c.vz);j.addProperty("ground",p.onGround());
        c.stamina=c.limits.stamina;c.grounded=p.onGround();c.low=p.getPose()==Pose.CROUCHING;
        j.addProperty("motion_version",c.framedMovement?2:1);if(c.framedMovement)j.addProperty("motion_step",c.frames.step());j.addProperty("sim_tick",p.serverLevel().getGameTime());j.add("motion",c.json());
        j.addProperty("crouch",p.getPose()==Pose.CROUCHING);send(p,j);
    }
    private static Entity entityHit(ServerPlayer p,Vec3 start,Vec3 end){
        Entity best=null;double distance=start.distanceToSqr(end);
        for(var e:p.level().getEntities(p,new AABB(start,end).inflate(.15),e->e.isPickable()&&(!(e instanceof ServerPlayer)||PVP.get()))){
            var hit=e.getBoundingBox().inflate(.1).clip(start,end);if(hit.isPresent()&&start.distanceToSqr(hit.get())<distance){best=e;distance=start.distanceToSqr(hit.get());}
        }return best;
    }
    private static Vec3 blockEnd(ServerPlayer p,Vec3 from,Vec3 to){
        double distance=from.distanceTo(to);Vec3 safe=from;int steps=Math.max(1,(int)Math.ceil(distance/4));
        for(int i=0;i<=steps;i++){Vec3 point=from.lerp(to,i/(double)steps);if(!p.level().hasChunkAt(BlockPos.containing(point)))break;safe=point;}
        return p.level().clip(new ClipContext(from,safe,ClipContext.Block.COLLIDER,ClipContext.Fluid.NONE,p)).getLocation();
    }
    private static void action(ServerPlayer p,Control c,String action,int weapon){
        long tick=p.server.getTickCount();int mask=MASK.get();
        if(action.equals("charge_on")){c.chargeStart=tick;c.chargeWeapon=weapon;return;}
        if(action.equals("charge_cancel")){c.chargeStart=-1;return;}
        if(action.equals("punch")&&(mask&Wire.PARRY)!=0&&tick>=c.limits.punchReady){
            fx(p,c,"punch",0);
            c.limits.punchReady=tick+11;c.parryUntil=tick+4;c.parryUsed=false;var eye=p.getEyePosition();var direction=p.getLookAngle();
            p.swing(InteractionHand.OFF_HAND,true);
            for(var control:sessions.values())for(var shot:control.shots)if(parry(p,c,shot))return;
            if(WorldProjectileParry.nearby(p)){c.parryUsed=true;c.blockPunch.clear();return;}
            var block=p.level().clip(new ClipContext(eye,eye.add(direction.scale(3.0)),ClipContext.Block.COLLIDER,ClipContext.Fluid.NONE,p));
            Vec3 end=block.getLocation();var hit=entityHit(p,eye,end);
            if(hit!=null){
                if(hit instanceof LivingEntity)hit.hurt(p.damageSources().playerAttack(p),4);
                hit.push(direction.x*.65,direction.y+.35,direction.z*.65);hit.hurtMarked=true;c.blockPunch.clear();
                p.serverLevel().sendParticles(ParticleTypes.CRIT,hit.getX(),hit.getY()+hit.getBbHeight()*.5,hit.getZ(),6,.2,.2,.2,.05);
            }else if(block.getType()==HitResult.Type.BLOCK)c.blockPunch.hit(p,block);
            else c.blockPunch.clear();return;
        }
        if(action.equals("offhand")&&tick>=c.offhandReady){c.offhandReady=tick+4;BlockInteractions.useOffhand(p);return;}
        if((mask&Wire.WEAPONS)==0||weapon<1||weapon>3||tick<c.limits.fireReady[weapon-1])return;
        boolean alt=action.equals("alternate");if(!alt&&!action.equals("fire"))return;
        long charged=c.chargeStart<0||c.chargeWeapon!=weapon?0:tick-c.chargeStart;c.chargeStart=-1;
        if(weapon==1&&alt&&charged<24)return;if(weapon==3&&tick<c.limits.railReady)return;
        if(weapon==2&&c.shots.size()+(alt?1:12)>96)return;
        c.limits.fireReady[weapon-1]=tick+(weapon==1?(alt?50:10):weapon==2?34:16);if(weapon==3)c.limits.railReady=tick+200;
        fx(p,c,action,weapon);
        Vec3 eye=p.getEyePosition(),direction=p.getLookAngle();MovementVisuals.muzzle(p,weapon,direction);
        if(weapon==2){
            if(alt)addShot(c,new Shot(p,eye,direction.scale(12+Math.min(1,charged/24.)*9).add(0,2,0),60,true));
            else for(int i=0;i<12;i++){var r=p.getRandom();Vec3 d=direction.add((r.nextDouble()-.5)*.16,(r.nextDouble()-.5)*.16,(r.nextDouble()-.5)*.16).normalize();addShot(c,new Shot(p,eye,d.scale(65+r.nextDouble()*20),30,false));}
        }else{
            Vec3 end=blockEnd(p,eye,eye.add(direction.scale(64)));var hit=entityHit(p,eye,end);
            if(hit!=null){end=hit.getBoundingBox().inflate(.1).clip(eye,end).orElse(end);hit.hurt(p.damageSources().playerAttack(p),weapon==3?16:alt?8:4);}
            double yaw=Math.toRadians(p.getYRot());Vec3 right=new Vec3(-Math.cos(yaw),0,-Math.sin(yaw));
            Vec3 muzzle=blockEnd(p,eye,eye.add(direction.scale(.35)).add(right.scale(.18)).add(0,-.14,0));
            c.visuals.removeIf(Entity::isRemoved);c.visuals.addAll(WeaponVisuals.beam(p,muzzle,end,weapon,alt));
            MovementVisuals.impact(p,end,false);
        }
        p.serverLevel().playSound(null,p.blockPosition(),weapon==2?SoundEvents.FIREWORK_ROCKET_BLAST:SoundEvents.CROSSBOW_SHOOT,SoundSource.PLAYERS,1,1);
    }
    private static void fx(ServerPlayer p,Control c,String action,int weapon){var j=message("fx");j.addProperty("event",++c.effectSequence);j.addProperty("weapon",weapon);j.addProperty("action",action);send(p,j);}
    private static void addShot(Control c,Shot shot){c.shots.add(shot);if(shot.visual!=null)c.visuals.add(shot.visual);}
    private static void clearEffects(Control c){if(c!=null){c.visuals.forEach(Entity::discard);c.visuals.clear();c.shots.clear();c.blockPunch.clear();}}
    private static boolean parry(ServerPlayer p,Control c,Shot shot){
        if(shot.boosted||c.parryUsed||!ownsMovement(p))return false;
        var eye=p.getEyePosition();var d=shot.position.subtract(eye);
        if(d.length()>=3.1||d.length()>=.05&&d.normalize().dot(p.getLookAngle())<=.7||blockEnd(p,eye,shot.position).distanceTo(shot.position)>=.15)return false;
        shot.boosted=true;shot.responsible=p.getUUID();shot.velocity=p.getLookAngle().scale(120);c.parryUsed=true;MovementVisuals.parry(p,shot.position);return true;
    }
    private static void projectiles(ServerPlayer p,Control c){
        c.visuals.removeIf(Entity::isRemoved);
        var damage=new HashMap<Entity,Float>();
        for(var it=c.shots.iterator();it.hasNext();){var shot=it.next();if(--shot.life<=0&&!shot.core){if(shot.visual!=null)shot.visual.discard();it.remove();continue;}
            for(var entry:sessions.entrySet()){
                var defender=entry.getValue();if(defender.parryUsed||defender.parryUntil<=0||p.server.getTickCount()>defender.parryUntil)continue;
                var player=p.server.getPlayerList().getPlayer(entry.getKey());if(player!=null&&player.level()==p.level()&&parry(player,defender,shot))break;
            }
            var actor=p.server.getPlayerList().getPlayer(shot.responsible);
            if(actor==null||actor.level()!=p.level()){if(shot.visual!=null)shot.visual.discard();it.remove();continue;}
            var to=shot.position.add(shot.velocity.scale(.05));if(!p.level().hasChunkAt(BlockPos.containing(to))){if(shot.visual!=null)shot.visual.discard();it.remove();continue;}
            Vec3 end=blockEnd(actor,shot.position,to);var hit=entityHit(actor,shot.position,end);boolean impact=hit!=null||end.distanceToSqr(to)>.0001||shot.life<=0;
            if(hit!=null)end=hit.getBoundingBox().inflate(.1).clip(shot.position,end).orElse(end);
            if(shot.visual!=null)shot.visual.follow(end,shot.velocity,shot.boosted);
            if(impact){
                if(shot.visual!=null)shot.visual.finish();
                if(shot.boosted||shot.core){
                    for(var e:p.level().getEntities(p,new AABB(end,end).inflate(3),e->e instanceof LivingEntity&&(!(e instanceof ServerPlayer)||PVP.get()))){double distance=e.position().distanceTo(end);if(distance<3&&blockEnd(actor,end,e.getEyePosition()).distanceTo(e.getEyePosition())<.2){e.hurt(actor.damageSources().playerAttack(actor),(float)(8*(1-distance/3)));var push=e.position().subtract(end).normalize().scale(1.5);e.push(push.x,push.y+.3,push.z);e.hurtMarked=true;}}
                    BlockInteractions.blast(actor,end,shot.core?2.5:1.75);
                    p.serverLevel().sendParticles(ParticleTypes.EXPLOSION,end.x,end.y,end.z,2,.25,.25,.25,0);
                }else{
                    if(hit!=null)damage.merge(hit,1f,Float::sum);
                    var block=BlockPos.containing(end.add(shot.velocity.normalize().scale(.01)));
                    if(p.level().hasChunkAt(block)&&BlockInteractions.projectileBreaks(p.level().getBlockState(block)))BlockInteractions.destroy(actor,block);
                    MovementVisuals.impact(actor,end,true);
                }
                it.remove();continue;
            }
            shot.position=to;if(shot.core)shot.velocity=shot.velocity.add(0,-1.2,0);
        }
        damage.forEach((hit,amount)->{hit.hurt(p.damageSources().playerAttack(p),amount);});
    }
    private static void stopPrivilegedMotion(ServerPlayer p){p.fallDistance=0;p.setDeltaMovement(Vec3.ZERO);p.hurtMarked=true;p.connection.send(new net.minecraft.network.protocol.game.ClientboundSetEntityMotionPacket(p));}
}
