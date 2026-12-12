package dev.nocontent.bridge.server;

import net.minecraft.server.level.ServerPlayer;
import net.minecraft.world.inventory.ClickType;
import net.minecraft.world.item.ItemStack;

/** One cursor per controller. Inventory stacks stay in their original slots while browsing. */
final class OffhandSelection {
    private int slot=-1;
    private ItemStack parked=ItemStack.EMPTY,selected=ItemStack.EMPTY;
    private static int menuSlot(int inventorySlot){return inventorySlot<9?36+inventorySlot:inventorySlot;}
    private static boolean ready(ServerPlayer p){return p.containerMenu==p.inventoryMenu&&p.inventoryMenu.getCarried().isEmpty();}
    private boolean tracked(ServerPlayer p){
        return slot>=0&&ItemStack.matches(parked,p.getInventory().getItem(slot))&&
            (p.getOffhandItem().isEmpty()||ItemStack.isSameItemSameTags(selected,p.getOffhandItem()));
    }
    private static boolean canSwap(ServerPlayer p,int inventorySlot,ItemStack offhand){
        var source=p.inventoryMenu.getSlot(menuSlot(inventorySlot));
        return (source.getItem().isEmpty()||source.mayPickup(p))&&
            (offhand.isEmpty()||source.mayPlace(offhand)&&offhand.getCount()<=source.getMaxStackSize(offhand));
    }
    private static void swap(ServerPlayer p,int inventorySlot){p.inventoryMenu.clicked(menuSlot(inventorySlot),40,ClickType.SWAP,p);}
    private void remember(ServerPlayer p,int inventorySlot){slot=inventorySlot;parked=p.getInventory().getItem(slot).copy();selected=p.getOffhandItem().copy();}
    private void sync(ServerPlayer p){p.getInventory().setChanged();p.inventoryMenu.broadcastChanges();}

    boolean select(ServerPlayer p,int target){
        if(target<0||target>=36||!ready(p))return false;
        boolean restore=tracked(p);
        if(restore&&target==slot){if(!canSwap(p,slot,p.getOffhandItem()))return false;swap(p,slot);slot=-1;sync(p);return true;}
        if(p.getInventory().getItem(target).isEmpty())return false;
        if(restore&&!canSwap(p,slot,p.getOffhandItem()))return false;
        if(!canSwap(p,target,restore?parked:p.getOffhandItem()))return false;
        if(restore)swap(p,slot);
        swap(p,target);remember(p,target);sync(p);return true;
    }
    boolean cycle(ServerPlayer p,int steps){
        if(!ready(p)||steps==0||Math.abs((long)steps)>8)return false;
        boolean changed=false;
        for(int count=0;count<Math.abs(steps);count++){
            boolean restore=tracked(p);int start=restore?slot:p.getInventory().selected;
            int target=-1;
            // Skip empty slots, armor and the parked previous offhand stack.
            for(int n=1;n<=36;n++){
                int candidate=Math.floorMod(start+Integer.signum(steps)*n,36);
                if(restore&&candidate==slot)continue;
                if(!p.getInventory().getItem(candidate).isEmpty()){target=candidate;break;}
            }
            if(target<0)break;
            if(!select(p,target))break;changed=true;
        }
        return changed;
    }
}
