package dev.nocontent.bridge;
public final class NcMath { private NcMath(){} public static double clamp(double v,double lo,double hi){return Math.max(lo,Math.min(hi,v));} public static long clamp(long v,long lo,long hi){return Math.max(lo,Math.min(hi,v));} public static int clamp(int v,int lo,int hi){return Math.max(lo,Math.min(hi,v));} }
