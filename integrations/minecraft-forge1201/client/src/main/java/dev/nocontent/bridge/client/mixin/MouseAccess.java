package dev.nocontent.bridge.client.mixin;
import net.minecraft.client.MouseHandler;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Invoker;
@Mixin(MouseHandler.class)
public interface MouseAccess {
    @Invoker("onPress") void ncPress(long window,int button,int action,int modifiers);
    @Invoker("onMove") void ncMove(long window,double x,double y);
    @Invoker("onScroll") void ncScroll(long window,double x,double y);
}
