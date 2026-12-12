package dev.nocontent.bridge.client;

import com.mojang.blaze3d.vertex.VertexConsumer;
import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.math.Axis;
import dev.nocontent.bridge.client.mixin.ParticleSprites;
import net.minecraft.client.*;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.client.particle.*;
import net.minecraft.resources.ResourceLocation;
import net.minecraft.util.Mth;
import net.minecraft.world.InteractionHand;
import net.minecraft.world.item.ItemDisplayContext;
import net.minecraft.world.phys.Vec3;
import net.minecraftforge.client.event.RenderHandEvent;
import net.minecraftforge.common.MinecraftForge;
import net.minecraftforge.event.TickEvent;
import org.joml.Vector3f;
import org.joml.Matrix4f;

/** Client-only view effects and the real Minecraft offhand item renderer. */
final class UltrakillClientVisuals {
    private static long punchStarted;
    private static boolean qaHand,qaStreaks;
    static void register(){MinecraftForge.EVENT_BUS.addListener(UltrakillClientVisuals::tick);}
    static void action(String action){if(action.equals("punch"))punchStarted=System.nanoTime();}
    static void hand(RenderHandEvent event){
        if(!BridgeClient.authoritative())return;event.setCanceled(true);
        if(event.getHand()!=InteractionHand.OFF_HAND||event.getItemStack().isEmpty())return;
        if(Boolean.getBoolean("nocontent.mechanicsQa")&&!qaHand){qaHand=true;System.out.println("[MECHANICS_QA] real_offhand_item_render=PASS item="+event.getItemStack());}
        var mc=Minecraft.getInstance();var pose=event.getPoseStack();pose.pushPose();pose.setIdentity();
        // GameRenderer retains the world view matrix globally while hands use
        // its inverse in their PoseStack. Keep that cancellation when replacing
        // the inherited pose; identity alone would attach the item to the world.
        pose.mulPoseMatrix(new Matrix4f(RenderSystem.getModelViewMatrix()).invert());
        double age=(System.nanoTime()-punchStarted)/1e9;
        double strike=age>=0&&age<.18?Math.sin(Math.PI*age/.18):0;
        // A camera-local socket, independent of vanilla or modded arm poses.
        // FIXED keeps each item's authored appearance without a second hand transform.
        pose.translate(-.40,-.32,-1.15-strike*.10);pose.mulPose(Axis.YP.rotationDegrees(42));pose.mulPose(Axis.ZP.rotationDegrees(-12));pose.scale(.40f,.40f,.40f);
        mc.getItemRenderer().renderStatic(mc.player,event.getItemStack(),ItemDisplayContext.FIXED,true,pose,event.getMultiBufferSource(),mc.level,event.getPackedLight(),net.minecraft.client.renderer.texture.OverlayTexture.NO_OVERLAY,mc.player.getId());
        pose.popPose();
    }
    private static void tick(TickEvent.ClientTickEvent event){
        if(event.phase!=TickEvent.Phase.END)return;
        var mc=Minecraft.getInstance();if(!BridgeClient.sliding()||mc.player==null||mc.level==null||mc.screen!=null)return;
        var sprites=((ParticleSprites)mc.particleEngine).ncSprites();var sprite=sprites.get(new ResourceLocation("electric_spark"));
        if(sprite==null)return;
        if(Boolean.getBoolean("nocontent.mechanicsQa")&&!qaStreaks){qaStreaks=true;System.out.println("[MECHANICS_QA] predicted_slide_streaks=PASS sprite=electric_spark");}
        Vec3 velocity=mc.player.getDeltaMovement().scale(20),axis=new Vec3(velocity.x,0,velocity.z).normalize();if(axis.lengthSqr()<.01)return;
        var camera=mc.gameRenderer.getMainCamera();Vec3 eye=camera.getPosition();
        Vec3 forward=new Vec3(camera.getLookVector()),right=new Vec3(new Vector3f(1,0,0).rotate(camera.rotation())),up=new Vec3(new Vector3f(0,1,0).rotate(camera.rotation()));
        var random=mc.level.random;
        for(int i=0;i<4;i++){
            double angle=random.nextDouble()*Math.PI*2,radius=.5+random.nextDouble()*.48,distance=.8+random.nextDouble()*.8;
            Vec3 at=eye.add(forward.scale(distance)).add(right.scale(Math.cos(angle)*radius*1.55)).add(up.scale(Math.sin(angle)*radius));
            boolean yellow=i==0;Vec3 line=yellow?axis.scale(Math.cos(Math.toRadians(20))).add(0,Math.sin(Math.toRadians(20)),0):axis;
            mc.particleEngine.add(new Streak(mc.level,sprite,at,axis.scale(-.8),line,(float)(.35+random.nextDouble()*.8),yellow?.022f:.018f,yellow?1:178/255f,yellow?253/255f:178/255f,yellow?114/255f:178/255f,.05f+random.nextFloat()*.35f,3+random.nextInt(3)));
        }
    }
    private static final class Streak extends TextureSheetParticle {
        private final Vec3 axis;private final float length,width,opacity;
        Streak(ClientLevel level,SpriteSet sprites,Vec3 at,Vec3 velocity,Vec3 axis,float length,float width,float r,float g,float b,float alpha,int life){
            super(level,at.x,at.y,at.z);this.sprite=sprites.get(level.random);this.axis=axis.normalize();this.length=length;this.width=width;this.opacity=alpha;
            xd=velocity.x;yd=velocity.y;zd=velocity.z;gravity=0;friction=1;hasPhysics=false;lifetime=life;setColor(r,g,b);setAlpha(alpha);
        }
        @Override public ParticleRenderType getRenderType(){return ParticleRenderType.PARTICLE_SHEET_TRANSLUCENT;}
        @Override public void render(VertexConsumer out,Camera camera,float partial){
            Vec3 at=new Vec3(Mth.lerp(partial,xo,x),Mth.lerp(partial,yo,y),Mth.lerp(partial,zo,z)).subtract(camera.getPosition());
            Vec3 along=axis.scale(length*.5),across=axis.cross(at).normalize().scale(width*.5);if(across.lengthSqr()<1e-12)return;
            Vec3[] corners={at.subtract(along).subtract(across),at.subtract(along).add(across),at.add(along).add(across),at.add(along).subtract(across)};
            float[] u={getU0(),getU0(),getU1(),getU1()},v={getV1(),getV0(),getV0(),getV1()};float fade=opacity*Math.max(0,1-(age+partial)/lifetime);
            for(int i=0;i<4;i++)out.vertex((float)corners[i].x,(float)corners[i].y,(float)corners[i].z).uv(u[i],v[i]).color(rCol,gCol,bCol,fade).uv2(15728880).endVertex();
        }
    }
}

