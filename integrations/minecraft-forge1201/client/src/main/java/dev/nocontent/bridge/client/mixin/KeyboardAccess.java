package dev.nocontent.bridge.client.mixin;
import net.minecraft.client.KeyboardHandler;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Invoker;
@Mixin(KeyboardHandler.class)
public interface KeyboardAccess {
    @Invoker("charTyped") void ncChar(long window,int codepoint,int modifiers);
}
