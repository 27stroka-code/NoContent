package dev.nocontent.bridge.client;
import com.google.gson.JsonObject;
import java.nio.file.*;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.components.Button;
import net.minecraft.client.gui.screens.PauseScreen;
import net.minecraft.client.gui.screens.inventory.InventoryScreen;
import net.minecraft.network.chat.Component;

/** Opt-in QA only: locates REAL widgets; the native host must click them via normal input. */
final class UiInteractionQa {
    private static String previous="";
    static void update(Minecraft mc){
        String path=System.getProperty("nocontent.uiQaPath");if(path==null||mc.player==null)return;
        if(Boolean.getBoolean("nocontent.offhandQa")){offhand(mc,path);return;}
        if(mc.screen==null)return;
        var screen=mc.screen;var target=new JsonObject();
        if(screen instanceof PauseScreen){
            for(var child:screen.children())if(child instanceof Button b&&b.getMessage().getString().equals(Component.translatable("menu.returnToGame").getString())){
                target.addProperty("phase","resume");target.addProperty("x",(b.getX()+b.getWidth()*.5)/screen.width);target.addProperty("y",(b.getY()+b.getHeight()*.5)/screen.height);break;
            }
        }else if(screen instanceof InventoryScreen inventory){
            boolean carried=!mc.player.inventoryMenu.getCarried().isEmpty();
            String phase=carried?"carried":mc.player.inventoryMenu.getSlot(45).hasItem()?"offhand":mc.player.inventoryMenu.getSlot(36).getItem().is(net.minecraft.world.item.Items.COBBLESTONE)&&mc.player.inventoryMenu.getSlot(36).getItem().getCount()==64?"placed":"missing";
            var slot=mc.player.inventoryMenu.getSlot(carried?36:45);
            target.addProperty("phase",phase);target.addProperty("x",(inventory.getGuiLeft()+slot.x+8.)/screen.width);target.addProperty("y",(inventory.getGuiTop()+slot.y+8.)/screen.height);
        }
        if(!target.has("phase"))return;String json=target.get("phase").getAsString()+" "+target.get("x").getAsDouble()+" "+target.get("y").getAsDouble();if(json.equals(previous))return;
        try{Path file=Path.of(path),staged=Path.of(path+".tmp");Files.writeString(staged,json);Files.move(staged,file,StandardCopyOption.REPLACE_EXISTING);previous=json;}
        catch(java.io.IOException e){throw new IllegalStateException("UI QA target could not be written",e);}
    }
    private static void offhand(Minecraft mc,String path){
        var inv=mc.player.getInventory();var hand=mc.player.getOffhandItem();String phase="invalid";
        if(hand.is(net.minecraft.world.item.Items.TORCH)&&hand.getCount()==7&&inv.getItem(0).is(net.minecraft.world.item.Items.DIRT)&&inv.getItem(0).getCount()==12)phase="initial";
        if(hand.is(net.minecraft.world.item.Items.DIRT)&&hand.getCount()==12&&inv.getItem(0).is(net.minecraft.world.item.Items.TORCH))phase="dirt";
        if(hand.is(net.minecraft.world.item.Items.DIAMOND_PICKAXE)&&hand.getDamageValue()==17&&inv.getItem(9).is(net.minecraft.world.item.Items.TORCH)&&inv.getItem(0).is(net.minecraft.world.item.Items.DIRT))phase="pickaxe";
        if(hand.is(net.minecraft.world.item.Items.OAK_LOG)&&hand.getCount()==8&&inv.getItem(35).is(net.minecraft.world.item.Items.TORCH)&&inv.getItem(9).is(net.minecraft.world.item.Items.DIAMOND_PICKAXE))phase="log";
        int total=0;for(int i=0;i<inv.getContainerSize();i++)total+=inv.getItem(i).getCount();
        if(total!=28||!mc.player.containerMenu.getCarried().isEmpty())phase="invalid";
        double x=.5,y=.5;
        if(mc.screen instanceof InventoryScreen inventory){var slot=mc.player.inventoryMenu.getSlot(35);x=(inventory.getGuiLeft()+slot.x+8.)/inventory.width;y=(inventory.getGuiTop()+slot.y+8.)/inventory.height;}
        String state=phase+" "+x+" "+y;if(state.equals(previous))return;
        try{Path file=Path.of(path),staged=Path.of(path+".tmp");Files.writeString(staged,state);Files.move(staged,file,StandardCopyOption.REPLACE_EXISTING);previous=state;System.out.println("[OFFHAND_QA] "+state+" selected="+inv.selected+" total="+total);}
        catch(java.io.IOException e){throw new IllegalStateException("Offhand QA state could not be written",e);}
    }
}
