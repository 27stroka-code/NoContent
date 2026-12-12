package dev.nocontent.bridge.client.mixin;
import java.util.Map;
import net.minecraft.client.particle.ParticleEngine;
import net.minecraft.client.particle.SpriteSet;
import net.minecraft.resources.ResourceLocation;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;
@Mixin(ParticleEngine.class)
public interface ParticleSprites {
    @Accessor("spriteSets") Map<ResourceLocation,SpriteSet> ncSprites();
}
