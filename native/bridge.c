#include <jsmodules/JSCModuleExtension.h>
#include "screen.h"
#include <string.h>
static Screen ui;
static JSValue render(JSContext *ctx, JSValueConst self,int argc,JSValueConst *args){
    (void)self;
    int cmd,x,y;
    if(argc<4 || JS_ToInt32(ctx,&cmd,args[1]) || JS_ToInt32(ctx,&x,args[2]) || JS_ToInt32(ctx,&y,args[3])) return JS_EXCEPTION;
    if(cmd==2){stop(&ui);return JS_UNDEFINED;}
    size_t n=0;
    uint8_t *data=JS_GetArrayBuffer(ctx,&n,args[0]);
    if(!data || n<W*H*4) return JS_ThrowTypeError(ctx,"expected 560x170 buffer");
    if(cmd==3) open_screen(&ui);
    if(cmd==1 && tap(&ui,x,y)) return JS_NewInt32(ctx,1);
    if(ui.view==HOME || ui.view==TOOLS || ui.view==TEXT_TEST || ui.view==FREQ_PICK || ui.view==VOLT_PICK || ui.view==FREQ_CONFIRM){
        Boost before=ui.boost;
        TextState job=ui.text.data;
        if(cmd!=3)boost_refresh(&ui.boost);
        if(ui.view!=HOME)text_refresh(&ui.text);
        int unlocked=confirm_tick(&ui);
        int fast=ui.boost.busy || ui.confirm_after || (ui.view!=HOME && ui.text.data.state==JOB_WORK);
        if(!cmd && !unlocked && !memcmp(&before,&ui.boost,sizeof before) && !memcmp(&job,&ui.text.data,sizeof job))
            return JS_NewInt32(ctx,fast?18:10);
        Surface frame={(uint32_t*)data,W,H};
        if(!cmd && ui.view==HOME && before.busy==ui.boost.busy)update_home(frame,&ui);
        else draw(frame,&ui);
        return JS_NewInt32(ctx,fast?16:8);
    }
    if(cmd==0) step(&ui);
    if(!cmd && ui.view==STRESS && ui.stress.state==ACTIVE && ui.stress.blocks)
        return JS_NewInt32(ctx,6);
    draw((Surface){(uint32_t*)data,W,H},&ui);
    return JS_NewInt32(ctx,ui.view==RUN?2:ui.view==STRESS && ui.stress.state==ACTIVE?4:0);
}
static int init_module(JSContext *ctx,JSModuleDef *m){
    return JS_SetModuleExport(ctx,m,"default",JS_NewCFunction(ctx,render,"render",4));
}
static JSModuleDef *load_module(JSContext *ctx,const char *name){
    JSModuleDef *m=JS_NewCModule(ctx,name,init_module);
    if(m) JS_AddModuleExport(ctx,m,"default");
    return m;
}
__attribute__((visibility("default"))) void custom_init_jsapis(void){
    registerCModuleLoader("penbench",load_module);
}
