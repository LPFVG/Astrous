package com.astrous.phone;

import java.util.function.BiConsumer;


final class ExpressionStream {
    static final String[] NAMES=("neutral happy angry sad surprised scared sleepy bored confused thinking love wink dizzy dead "+
            "curious suspicious excited listen shake snap smug proud shy cry relieved panic yawn smirk pleading focus").split(" ");
    private final StringBuilder tag=new StringBuilder();
    private static int lookup(String name){
        return switch(name){
            case "sleep" -> 6;
            case "listening" -> 17;
            case "speaking" -> 0;
            case "squint" -> 15;
            default -> java.util.Arrays.asList(NAMES).indexOf(name);
        };
    }
    void feed(String text, BiConsumer<Integer,String> emit){
        int cue=-1;
        StringBuilder visible=new StringBuilder();
        for(int i=0;i<text.length();i++){
            char c=text.charAt(i);
            if(c=='['){visible.append(tag);tag.setLength(0);tag.append(c);}
            else if(tag.length()==0) visible.append(c);
            else if(c==']'){
                int id=lookup(tag.substring(1));
                if(id<0) visible.append(tag).append(c);
                else {
                    if(cue>=0 || visible.length()>0) emit.accept(cue,visible.toString());
                    cue=id;
                    visible.setLength(0);
                }
                tag.setLength(0);
            } else if(c>='a' && c<='z' && tag.length()<16) tag.append(c);
            else {visible.append(tag).append(c);tag.setLength(0);}
        }
        if(cue>=0 || visible.length()>0) emit.accept(cue,visible.toString());
    }
    String finish(){String rest=tag.toString();tag.setLength(0);return rest;}
}
