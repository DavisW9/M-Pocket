// m pocket for Cardputer Zero. UI runs on one thread; networking uses a private helper process.
#include "lvgl.h"
#include "json.hpp"
#include <algorithm>
#include <chrono>
#include <string>
#include <vector>
#include <unordered_map>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <csignal>
#include <cmath>
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>
using json=nlohmann::json;
extern "C" {extern const lv_font_t mpocket_unicode_12,mpocket_unicode_14,mpocket_unicode_16,mpocket_emoji_12,mpocket_emoji_14,mpocket_emoji_16;}
static lv_font_t uiFont12,uiFont14,uiFont16,unicodeFont12,unicodeFont14,unicodeFont16;
static lv_obj_t *feedViewport,*feedText,*progress,*head,*body,*foot,*qr,*topbar,*card,*meta,*brand,*brandMark,*keybar,*choices;
static lv_obj_t *menuKeys[6],*menuText[6],*menuValues[6],*symBadge;
static lv_obj_t *timelineBar,*timelineTitle,*timelineTab,*postPanel,*avatar,*avatarLetter,*accountLabel,*postActions,*threadHint,*separator,*mediaCanvas;
static uint8_t mediaPixels[320*138*2];
static int mediaIndex=0,mediaCount=0,mediaWidth=0,mediaHeight=0,mediaZoom=256,mediaPanX=0,mediaPanY=0;
static bool reduceAnimations=false, timelineOffline=false, focusMode=false, cacheEnabled=true, offlineCanRetry=false, offlineRetryAppend=false;
static int cacheCount=0;static std::string cacheRefreshed;
static std::string offlineRefreshed;
static bool darkTheme=false,largeText=false,busy=false,home=false,endOfFeed=false,running=true;
static int themeColor=5;
static const char *themeNames[]={"Red","Orange","Yellow","Green","Blue","Purple"};
static const uint32_t themeAccents[]={0x9f303b,0x964b18,0x786000,0x256b45,0x2c5795,0x563acc};
static const uint32_t themeLight[]={0xffb5b9,0xffc79f,0xf0d77a,0xa8dfba,0xb3cdfb,0xd8c9ee};
static const uint32_t themePaper[]={0xfff1f1,0xfff1e8,0xfff8df,0xeef8f0,0xedf3ff,0xf3effa};
static const uint32_t themeDarkPaper[]={0x2a1b20,0x2c211a,0x292618,0x1a2820,0x1a2231,0x21192d};
static const uint32_t themeDarkPanels[]={0x3a252b,0x3b2b20,0x38321b,0x23382a,0x232f42,0x382949};
// This is only an authentication indicator. Access tokens stay in the helper process.
static std::string token,server="mastodon.social",input,notice;
struct Post {std::string title,body,id;int scroll=0;int replies=0,boosts=0,favourites=0;std::string target,acct,visibility="public",warning;bool revealed=false,boosted=false,favourited=false;int images=0;std::string accountID;bool bookmarked=false;};
static std::vector<Post> posts,savedPosts,nestedPosts,profileSourcePosts;
static bool profilePostsView=false,profileSourceSearch=false;static int profileSourceIndex=0;static std::string profileSourceTitle;
static bool nestedView=false,threadReturnNotifications=false;
static int nestedIndex=0;
static std::string nestedTitle;
static bool searchView=false;static int savedIndex=0;
static std::string viewTitle="Search";
static std::string replyTarget,replyVisibility;
static json listItems=json::array();
static int listIndex=0,detailScroll=0;
static std::string selectedAccount,profileDetail,editTarget,editText,editWarning;
static bool following=false,followRequested=false,profileReturnPost=false;
static int indexPost=0;
enum Mode {Settings,OfflineSettings,OfflineClearConfirm,Help,Browse,ServerChoice,Server,Token,TokenHelp,AuthFallback,QR,Compose,Confirm,Search,AccountSearch,AccountList,Profile,Notifications,QuickActions,PostMenu,EditText,EditWarning,EditConfirm,DeleteConfirm,ImageView,Offline};
static Mode mode=Browse,offlineReturn=Browse;
static bool symLocked=false,symHeld=false,symChord=false;
static double symPressedAt=0;
static double nowSeconds();
static bool textEntryMode(){return mode==Server||mode==Token||mode==Compose||mode==Search||mode==AccountSearch||mode==EditText||mode==EditWarning;}
static bool symbolLayerActive(){return textEntryMode()&&(symLocked||symHeld);}
static void draw();
static void key(int k,const std::string &text,bool repeat);
static lv_obj_t *effectCanvas,*exitPanel,*exitFill;
static std::string pendingOp;
static uint32_t effectPixels[320*170];
enum Effect {NoEffect,LikeEffect,BoostEffect,PostEffect,ImageEffect};
static lv_obj_t *refreshLabel;
static Effect effect=NoEffect;
static uint32_t effectStarted=0,escapeStarted=0,lastEffectFrame=0;
static bool escapeHeld=false;
static void startEffect(Effect kind){if(reduceAnimations)return;effect=kind;effectStarted=lv_tick_get();lastEffectFrame=effectStarted-34;}
static void escapePress(){if(escapeHeld)return;escapeHeld=true;escapeStarted=lv_tick_get();lv_obj_remove_flag(exitPanel,LV_OBJ_FLAG_HIDDEN);lv_obj_move_foreground(exitPanel);lv_obj_set_width(exitFill,1);}
static void escapeRelease(){if(!escapeHeld)return;uint32_t elapsed=lv_tick_get()-escapeStarted;escapeHeld=false;lv_obj_add_flag(exitPanel,LV_OBJ_FLAG_HIDDEN);if(elapsed<300)key(27,"",false);}
static void cancelEscape(){escapeHeld=false;if(exitPanel)lv_obj_add_flag(exitPanel,LV_OBJ_FLAG_HIDDEN);}
static void updateEffects(){
    uint32_t now=lv_tick_get();
    if(escapeHeld){uint32_t elapsed=now-escapeStarted;if(elapsed>=3000){escapeHeld=false;running=false;}else lv_obj_set_width(exitFill,std::max(1,(int)(240*elapsed/3000)));}
    if(refreshLabel){if(busy && pendingOp=="feed") {lv_obj_remove_flag(refreshLabel,LV_OBJ_FLAG_HIDDEN);lv_obj_move_foreground(refreshLabel);if(reduceAnimations)lv_label_set_text(refreshLabel,"Refreshing...");else {const char *frames[]={"| Refreshing","/ Refreshing","- Refreshing","\\ Refreshing"};lv_label_set_text(refreshLabel,frames[(now/180)%4]);}} else lv_obj_add_flag(refreshLabel,LV_OBJ_FLAG_HIDDEN);}
    if(effect==NoEffect)return;
    uint32_t elapsed=now-effectStarted;uint32_t duration=effect==LikeEffect?850:effect==ImageEffect?850:1000;
    if(elapsed>=duration){if(effect==ImageEffect)lv_image_set_scale(mediaCanvas,256);effect=NoEffect;lv_obj_add_flag(effectCanvas,LV_OBJ_FLAG_HIDDEN);return;}
    if(now-lastEffectFrame<33)return;
    lastEffectFrame=now;
    if(effect==ImageEffect){float t=elapsed/(float)duration;float ease=1.f-(1.f-t)*(1.f-t)*(1.f-t);lv_image_set_scale(mediaCanvas,64+(int)(192*ease));return;}
    lv_obj_remove_flag(effectCanvas,LV_OBJ_FLAG_HIDDEN);lv_obj_move_foreground(effectCanvas);lv_canvas_fill_bg(effectCanvas,lv_color_black(),LV_OPA_TRANSP);
    if(effect==PostEffect){
        // A folded paper plane follows a gently accelerating path towards the upper right.
        float p=elapsed/(float)duration, travel=p*p*(3.f-2.f*p);
        float cx=95.f+220.f*travel,cy=116.f-140.f*travel;
        auto inside=[](float x,float y,float ax,float ay,float bx,float by,float cx,float cy){
            auto cross=[](float px,float py,float qx,float qy,float rx,float ry){return (px-rx)*(qy-ry)-(qx-rx)*(py-ry);};
            float a=cross(x,y,ax,ay,bx,by),b=cross(x,y,bx,by,cx,cy),c=cross(x,y,cx,cy,ax,ay);
            return !((a<0||b<0||c<0)&&(a>0||b>0||c>0));
        };
        int left=std::max(0,(int)cx-47),right=std::min(319,(int)cx+47);
        int top=std::max(0,(int)cy-36),bottom=std::min(169,(int)cy+36);
        for(int y=top;y<=bottom;y++)for(int x=left;x<=right;x++){
            float dx=x-cx,dy=y-cy;uint32_t color=0;
            if(inside(dx,dy,-42,1,42,-32,-8,9))color=0xf9f3ff;
            else if(inside(dx,dy,-8,9,42,-32,18,31))color=0xd4bce8;
            else if(inside(dx,dy,-8,9,18,31,-6,21))color=0xa584c3;
            if(color)lv_canvas_set_px(effectCanvas,x,y,lv_color_hex(color),LV_OPA_COVER);
        }
        return;
    }
    if(effect==LikeEffect){
        float t=elapsed/1000.f;float scale=t<0.22f?0.28f+3.6f*t:t<0.38f?1.07f-0.7f*(t-0.22f):0.96f;
        float radius=13.f*scale;
        for(int y=45;y<120;y++)for(int x=118;x<202;x++){
            float px=(x-160)/radius,py=-(y-80)/radius;float a=px*px+py*py-1.f;
            if(a*a*a-px*px*py*py*py<0)lv_canvas_set_px(effectCanvas,x,y,lv_color_hex(0xff6b78),LV_OPA_COVER);
            else if(t<0.45f){float d=std::sqrt((float)((x-160)*(x-160)+(y-80)*(y-80)));float ring=14+65*t;if(std::abs(d-ring)<1.6f)lv_canvas_set_px(effectCanvas,x,y,lv_color_hex(0xffa2ac),LV_OPA_70);}
        }
    }else{
        float p=elapsed/(float)duration;float hx=-25+370*p,hy=-15+200*p;
        for(int y=0;y<170;y++)for(int x=0;x<320;x++){
            float dx=x-hx,dy=y-hy;float along=(dx*0.88f+dy*0.475f),across=(-dx*0.475f+dy*0.88f);
            if(along>=-115&&along<=5){float width=along>-9?9.f:std::max(1.f,8.f*(along+115)/106.f);if(std::abs(across)<width)lv_canvas_set_px(effectCanvas,x,y,lv_color_hex(along>-9?0xffffff:along>-45?0xd9c6ff:0x9c7be0),along>-45?LV_OPA_COVER:LV_OPA_70);}
        }
    }
}
static void updateSymBadge(){
    if(!symBadge)return;
    bool active=textEntryMode()&&(symLocked||symHeld);
    if(active)lv_obj_remove_flag(symBadge,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(symBadge,LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(symBadge,symHeld?"SYM HOLD":"SYM LOCK");
}
static void resetSymLayer(){symLocked=false;symHeld=false;symChord=false;symPressedAt=0;updateSymBadge();}
static void handleSymKey(bool pressed){
    if(!textEntryMode()){resetSymLayer();return;}
    if(pressed){if(!symHeld){symHeld=true;symChord=false;symPressedAt=nowSeconds();}}
    else if(symHeld){double duration=nowSeconds()-symPressedAt;if(!symChord&&duration<0.30)symLocked=!symLocked;symHeld=false;symChord=false;symPressedAt=0;}
    updateSymBadge();draw();
}
static double nowSeconds(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
static double nextPoll=0;
static int commandFD=-1,responseFD=-1;
static pid_t helperPID=-1;
static std::string outgoing,incoming;
static unsigned serial=0,pendingID=0;
static bool pendingAppend=false;
static void send(json command,bool foreground=true){
    if(foreground){pendingID=++serial;command["id"]=pendingID;pendingOp=command.at("op").get<std::string>();busy=true;}
    else command["id"]=0;
    outgoing+=command.dump()+"\n";
}
static void savePreferences(){send({{"op","save_prefs"},{"dark",darkTheme},{"large",largeText},{"color",themeColor},{"reduce_animations",reduceAnimations},{"focus",focusMode}},false);}
static bool showQR(const std::string &url){return lv_qrcode_update(qr,url.data(),url.size())==LV_RESULT_OK;}
static void applyTheme() {
    const uint32_t paper=darkTheme?themeDarkPaper[themeColor]:themePaper[themeColor];
    const uint32_t ink=darkTheme?0xeee7f8:0x302740;
    const uint32_t muted=darkTheme?0xbaaccb:0x726585;
    const uint32_t green=darkTheme?themeLight[themeColor]:themeAccents[themeColor];
    lv_obj_set_style_bg_color(lv_screen_active(),lv_color_hex(paper),0);
    lv_obj_set_style_text_color(feedText,lv_color_hex(ink),0);
    lv_obj_set_style_bg_color(progress,lv_color_hex(green),0);
    lv_obj_set_style_text_color(brandMark,lv_color_hex(green),0);
    for(auto *o:{body,brand}) lv_obj_set_style_text_color(o,lv_color_hex(ink),0);
    lv_obj_set_style_text_color(symBadge,lv_color_hex(green),0);
    lv_obj_set_style_text_color(foot,lv_color_hex(0xf3effa),0);
    lv_obj_set_style_text_color(head,lv_color_hex(muted),0); lv_obj_set_style_text_color(meta,lv_color_hex(green),0);
    lv_obj_set_style_bg_color(topbar,lv_color_hex(darkTheme?themeDarkPanels[themeColor]:themeLight[themeColor]),0);
    lv_obj_set_style_bg_color(keybar,lv_color_hex(darkTheme?themeDarkPanels[themeColor]:themeAccents[themeColor]),0);
    for(int i=0;i<6;i++) {
        lv_obj_set_style_bg_color(menuKeys[i],lv_color_hex(darkTheme?themeDarkPanels[themeColor]:themePaper[themeColor]),0);
        lv_obj_set_style_text_color(menuKeys[i],lv_color_hex(green),0);
        lv_obj_set_style_text_color(menuText[i],lv_color_hex(ink),0);
        lv_obj_set_style_text_color(menuValues[i],lv_color_hex(muted),0);
    }
}
static void draw() {
    if(!textEntryMode()&&(symLocked||symHeld))resetSymLayer();
    applyTheme();
    updateSymBadge();
    const bool isQR=mode==QR;
    auto visible=[](lv_obj_t *o,bool show){if(show) lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);};
    visible(feedViewport,false); visible(progress,false);
    lv_obj_set_pos(feedViewport,33,55);lv_obj_set_size(feedViewport,274,64);lv_obj_set_width(feedText,274);
    visible(qr,isQR); visible(topbar,!isQR); visible(brand,!isQR); visible(brandMark,!isQR); visible(keybar,!isQR);
    visible(mediaCanvas,mode==ImageView);
    visible(card,false); visible(choices,false); visible(meta,false);
    bool timeline=mode==Browse && !posts.empty();
    for(auto *o:{timelineBar,timelineTitle,timelineTab,postPanel,avatar,avatarLetter,accountLabel,postActions,threadHint,separator})visible(o,timeline);
    if(timeline){visible(topbar,false);visible(brand,false);visible(brandMark,false);visible(head,false);if(focusMode){for(auto *o:{avatar,avatarLetter,postActions,threadHint,separator})visible(o,false);const int top=33+lv_font_get_line_height(&uiFont12)+3;lv_obj_set_pos(feedViewport,12,top);lv_obj_set_size(feedViewport,296,138-top);lv_obj_set_width(feedText,296);}}else visible(head,!isQR);
    lv_obj_set_pos(body,12,43); lv_obj_set_size(body,296,95); lv_obj_set_style_text_font(body,largeText?&uiFont16:&uiFont14,0);
    lv_label_set_text(brand,"pocket");
    if(isQR) {
        lv_label_set_text(head,""); lv_label_set_text(foot,"");
        lv_obj_set_pos(body,172,10); lv_obj_set_size(body,140,150); lv_obj_set_style_text_font(body,&uiFont12,0);
        std::string qrServer=server;
        if(qrServer.size()>18) qrServer=qrServer.substr(0,15)+"...";
        const std::string qrInstructions=qrServer+"\n\nScan with phone.\nApprove access.\n\nSign-in finishes\nautomatically."+(busy?"\n\nWaiting for server...":"\n\nA  Access token\nEsc  Cancel");
        lv_label_set_text(body,qrInstructions.c_str()); return;
    }
    if(mode==Offline){lv_label_set_text(head,"CONNECTION LOST");lv_obj_set_style_text_font(body,&uiFont14,0);lv_label_set_text(body,"Connection lost\n\nError: NETWORK_UNAVAILABLE\nCheck Wi-Fi and try again.");lv_label_set_text(foot,offlineCanRetry?"R Retry                      Esc Back":"Esc Back");return;}
    if(mode==ImageView){visible(topbar,false);visible(brand,false);visible(brandMark,false);visible(head,false);lv_label_set_text(body,"");lv_label_set_text(foot,notice.empty()?"Z/C Image 1/2 Zoom A/D F/X Pan Esc":notice.c_str());return;}
    if(mode==OfflineSettings||mode==OfflineClearConfirm){
        lv_label_set_text(head,"OFFLINE CACHE");lv_obj_set_style_text_font(body,largeText?&uiFont16:&uiFont12,0);
        std::string details=mode==OfflineClearConfirm?"Clear saved timeline?\nThis cannot be undone.":std::string("Cache: ")+(cacheEnabled?"On":"Off")+"\nSaved posts: "+std::to_string(cacheCount)+" / 20\nUpdated: "+(cacheRefreshed.empty()?"None":cacheRefreshed)+"\nExpires after 7 days";
        lv_label_set_text(body,details.c_str());lv_label_set_text(foot,notice.empty()?(mode==OfflineClearConfirm?"Y Clear  N Cancel":"1 On/Off  2 Clear  Esc Back"):notice.c_str());return;
    }
    if(mode==Settings || mode==ServerChoice) {
        const bool settings=mode==Settings;
        lv_label_set_text(head,settings?"SETTINGS":"SERVER");visible(choices,true);lv_label_set_text(body,"");
        const char *labels[]={"Appearance","Text size","Server","Keyboard","Sign out","Color"};
        const char *servers[]={"mastodon.social","mastodon.online","Another server..."};
        for(int i=0;i<6;i++) {
            bool show=settings || i<3; visible(menuKeys[i],show); visible(menuText[i],show); visible(menuValues[i],show);
            if(!show) continue;
            lv_label_set_text(menuText[i],settings?labels[i]:servers[i]);
            std::string value=settings?(i==0?(darkTheme?"Dark":"Light"):i==1?(largeText?"Large":"Normal"):i==2?server:i==3?"Shortcuts":i==4?(token.empty()?"Not signed in":"Saved login"):themeNames[themeColor]):"";
            lv_label_set_text(menuValues[i],value.c_str());
        }
        std::string footer=settings?(std::string("7 ")+(reduceAnimations?"Reduced":"Full")+"  8 Focus "+(focusMode?"On":"Off")+"  9 Cache"):"1-3 Select  Esc Back";lv_label_set_text(foot,footer.c_str());return;
    }
    if(mode==Help) {
        lv_label_set_text(head,"KEYBOARD"); lv_obj_set_pos(body,12,37); lv_obj_set_height(body,106);lv_obj_set_style_text_font(body,&uiFont12,0);
        lv_label_set_text(body,"Z/C Posts  F/X Scroll  W Reveal CW\nB Boost  P Reply  V Like  M Image\nI Thread  Q Search  G Favorites\nJ Notices  U Accounts  E Edit/Delete\nN Write  K Actions  S Server  L Sign in"); lv_label_set_text(foot,"A  Manual access token                Esc  Back"); return;
    }

    if(mode==Server) { lv_label_set_text(head,"SERVER"); lv_label_set_text(body,("Your server address\n\n"+input+"_").c_str()); lv_label_set_text(foot,"Enter  Save                         Esc  Back"); return; }
    if(mode==AuthFallback) {
        lv_label_set_text(head,"SIGN-IN OPTIONS");lv_obj_set_style_text_font(body,&uiFont12,0);
        lv_obj_set_pos(body,12,39);lv_obj_set_size(body,296,103);
        lv_label_set_text(body,(notice+"\n\n1  Retry QR sign-in\n2  Use an access token").c_str());
        lv_label_set_text(foot,"Manual sign-in goes directly to your server");return;
    }
    if(mode==TokenHelp) {
        lv_label_set_text(head,"MANUAL SIGN-IN");lv_obj_set_pos(body,12,38);lv_obj_set_size(body,296,106);lv_obj_set_style_text_font(body,&uiFont12,0);
        lv_label_set_text(body,("On "+server+":\nPreferences > Development > New app\nEnable read and write scopes.\nSave, then copy Your access token.\nKeep the token private.").c_str());
        lv_label_set_text(foot,"Enter  Type token                     Esc  Back");return;
    }
    if(mode==Token) {
        lv_label_set_text(head,"ACCESS TOKEN");lv_obj_set_style_text_font(body,&uiFont12,0);
        std::string masked(std::min<size_t>(input.size(),34),'*');
        lv_label_set_text(body,(server+"\n\n"+masked+"_\n\n"+(notice.empty()?"Your access token, not your password.":notice)).c_str());
        lv_label_set_text(foot,busy?"Checking token...":"Enter Sign in   Esc Cancel");return;
    }
    if(mode==Search || mode==AccountSearch) {lv_label_set_text(head,mode==Search?"SEARCH POSTS":"SEARCH ACCOUNTS");lv_label_set_text(body,("Search your server\n\n"+input+"_").c_str());lv_label_set_text(foot,notice.empty()?"Enter  Search                       Esc  Cancel":notice.c_str());return;}
    if(mode==AccountList || mode==Notifications || mode==Profile){
        const bool isProfile=mode==Profile;
        lv_label_set_text(head,isProfile?"PROFILE":mode==AccountList?"ACCOUNTS":"NOTIFICATIONS");
        std::string detail;
        if(isProfile)detail=profileDetail;
        else if(listItems.empty())detail="No results.";
        else {
            const auto &item=listItems.at(listIndex);
            if(mode==AccountList)detail=item.value("name",std::string())+"\n@"+item.value("acct",std::string())+"\n\n"+item.value("note",std::string());
            else detail=item.value("account",std::string())+"  "+item.value("type",std::string())+"\n\n"+item.value("body",std::string());
        }
        lv_label_set_text(body,"");visible(feedViewport,true);
        lv_obj_set_pos(feedViewport,12,38);lv_obj_set_size(feedViewport,292,104);lv_obj_set_width(feedText,292);
        lv_obj_set_style_text_font(feedText,largeText?&uiFont16:&uiFont12,0);lv_label_set_text(feedText,detail.c_str());
        lv_obj_update_layout(feedViewport);
        detailScroll=std::clamp(detailScroll,0,std::max(0,(int)lv_obj_get_height(feedText)-104));
        lv_obj_scroll_to_y(feedViewport,detailScroll,LV_ANIM_OFF);
        const char *hint=isProfile?(followRequested?"P Posts F Cancel A/X Scroll Esc":following?"P Posts F Unfollow A/X Scroll Esc":"P Posts F Follow A/X Scroll Esc"):(mode==AccountList?"Z/C Select  F/X Scroll  Enter Open":"Z/C Select  F/X Scroll  Enter Open");
        lv_label_set_text(foot,notice.empty()?hint:notice.c_str());return;
    }
    if(mode==QuickActions){lv_label_set_text(head,"POST ACTIONS");lv_obj_set_style_text_font(body,&uiFont12,0);lv_label_set_text(body,"1 Reply   2 Like   3 Boost\n4 Bookmark   5 View profile");lv_label_set_text(foot,notice.empty()?"1-5 Select   Esc Back":notice.c_str());return;}
    if(mode==PostMenu){lv_label_set_text(head,"POST ACTIONS");lv_label_set_text(body,"1  Edit your post\n2  Delete your post\n\nOnly your own posts can be changed.");lv_label_set_text(foot,notice.empty()?"1/2 Select  Esc Back":notice.c_str());return;}
    if(mode==EditText||mode==EditWarning){lv_label_set_text(head,mode==EditText?"EDIT POST":"CONTENT WARNING");lv_obj_set_style_text_font(body,&uiFont12,0);lv_label_set_text(body,input.empty()?"Type text (optional for warning)":input.c_str());lv_label_set_text(foot,mode==EditText?"Enter Next  Esc Cancel":"Enter Review  Esc Cancel");return;}
    if(mode==Confirm||mode==EditConfirm){lv_label_set_text(head,mode==Confirm?"READY TO POST?":"SAVE CHANGES?");lv_label_set_text(body,"");visible(feedViewport,true);lv_obj_set_pos(feedViewport,12,38);lv_obj_set_size(feedViewport,292,104);lv_obj_set_width(feedText,292);lv_obj_set_style_text_font(feedText,largeText?&uiFont16:&uiFont12,0);std::string review=mode==Confirm?input:editText+"\n\nCW: "+editWarning;lv_label_set_text(feedText,review.c_str());lv_obj_update_layout(feedViewport);detailScroll=std::clamp(detailScroll,0,std::max(0,(int)lv_obj_get_height(feedText)-104));lv_obj_scroll_to_y(feedViewport,detailScroll,LV_ANIM_OFF);lv_label_set_text(foot,notice.empty()?"F/X Scroll  Y Confirm  N Cancel":notice.c_str());return;}
    if(mode==DeleteConfirm){lv_label_set_text(head,mode==EditConfirm?"SAVE CHANGES?":"DELETE POST?");lv_obj_set_style_text_font(body,&uiFont12,0);lv_label_set_text(body,mode==EditConfirm?(editText+"\n\nCW: "+editWarning).c_str():"Delete this post? This cannot be undone.");lv_label_set_text(foot,notice.empty()?"Y Confirm  N Cancel":notice.c_str());return;}
    if(mode==Compose || mode==Confirm) { lv_label_set_text(head,mode==Confirm?"READY TO POST?":replyTarget.empty()?"WRITE / PUBLIC":"WRITE / REPLY"); lv_label_set_text(body,input.empty()?"What's happening?":input.c_str()); lv_label_set_text(foot,mode==Confirm?"Y  Publish                          N  Cancel":(!notice.empty()?notice.c_str():"Enter  Review                       Esc  Cancel")); return; }
    std::string h=home?"HOME":"LOCAL"; if(!posts.empty()) h+="  "+std::to_string(indexPost+1)+"/"+std::to_string(posts.size());
    lv_label_set_text(head,h.c_str());
    if(!searchView && token.empty() && posts.empty() && (notice.empty() || notice.find("rejected access")!=std::string::npos)) {
        lv_obj_set_style_text_font(body,&lv_font_montserrat_20,0); lv_obj_set_pos(body,12,49); lv_obj_set_height(body,54);
        lv_label_set_text(body,"m pocket");
        visible(meta,true); lv_obj_set_pos(meta,12,116);
        const std::string serverHint=server+" (S to change)";
        lv_label_set_text(meta,serverHint.c_str());
        lv_label_set_text(foot,"L Sign in   A Token   S Server   O Settings"); return;
    }
    if(!notice.empty() && posts.empty()) lv_label_set_text(body,notice.c_str());
    else if(!posts.empty()) {
        auto &selected=posts[indexPost];
        const uint32_t ink=darkTheme?0xe9e9f2:0x252437;
        const uint32_t subtle=darkTheme?0xaaaabd:0x686779;
        const uint32_t bg=darkTheme?0x191a29:0xffffff;
        lv_obj_set_style_bg_color(lv_screen_active(),lv_color_hex(darkTheme?themeDarkPaper[themeColor]:themePaper[themeColor]),0);
        lv_obj_set_style_bg_color(timelineBar,lv_color_hex(themeAccents[themeColor]),0);
        lv_obj_set_style_bg_color(postPanel,lv_color_hex(bg),0);
        lv_obj_set_style_bg_color(avatar,lv_color_hex(darkTheme?themeDarkPanels[themeColor]:themeLight[themeColor]),0);
        lv_obj_set_style_bg_color(separator,lv_color_hex(darkTheme?0x353646:0xe7e7ef),0);
        lv_obj_set_style_text_color(timelineTitle,lv_color_white(),0);lv_obj_set_style_text_color(timelineTab,lv_color_hex(0xded7ff),0);
        lv_obj_set_style_text_color(avatarLetter,lv_color_hex(darkTheme?themeLight[themeColor]:themeAccents[themeColor]),0);
        lv_obj_set_style_text_color(accountLabel,lv_color_hex(ink),0);
        lv_obj_set_style_text_color(feedText,lv_color_hex(ink),0);
        lv_obj_set_style_text_color(postActions,lv_color_hex(subtle),0);
        lv_obj_set_style_text_color(threadHint,lv_color_hex(subtle),0);
        lv_label_set_text(timelineTitle,timelineOffline&&!searchView?("Offline "+offlineRefreshed).c_str():searchView?("m  "+viewTitle).c_str():home?"m  Home":"m  Local");
        lv_label_set_text(timelineTab,(std::to_string(indexPost+1)+" / "+std::to_string(posts.size())).c_str());
        std::string initial="@";if(!selected.title.empty() && selected.title[0]>='A' && selected.title[0]<='Z')initial=selected.title.substr(0,1);else if(!selected.title.empty() && selected.title[0]>='a' && selected.title[0]<='z')initial=std::string(1,selected.title[0]-'a'+'A');
        lv_label_set_text(avatarLetter,initial.c_str());
        lv_label_set_text(accountLabel,selected.title.c_str());
        lv_label_set_text(postActions,(std::string(selected.favourited?"Liked ":"Likes ")+std::to_string(selected.favourites)+"   Replies "+std::to_string(selected.replies)+"   "+(selected.boosted?"Boosted ":"Boosts ")+std::to_string(selected.boosts)).c_str());
        lv_label_set_text(body,""); visible(feedViewport,true);
        auto &post=posts[indexPost];
        const lv_font_t *font=largeText?&uiFont16:&uiFont14;
        lv_obj_set_style_text_font(feedText,font,0);
        std::string shown=post.warning.empty()?post.body:"CW: "+post.warning+(post.revealed?"\n"+post.body:"\n\nW  Show post");
        lv_label_set_text(feedText,shown.c_str());
        lv_obj_update_layout(feedViewport);
        const int height=lv_obj_get_height(feedText), viewport=lv_obj_get_height(feedViewport);
        const int maximum=std::max(0,height-viewport);
        post.scroll=std::clamp(post.scroll,0,maximum);
        lv_obj_scroll_to_y(feedViewport,post.scroll,LV_ANIM_OFF);
        if(maximum>0) {
            visible(progress,true);
            int thumb=std::max(8,viewport*viewport/height);
            lv_obj_set_height(progress,thumb);
            lv_obj_set_y(progress,lv_obj_get_y(feedViewport)+(viewport-thumb)*post.scroll/maximum);
        }
    } else lv_label_set_text(body,searchView?"No matching posts.\n\nEsc to return to your feed.":home?"No posts yet.\n\nFollow a few accounts,\nthen refresh with R.":"No local posts.\n\nR to try again.");
    std::string hint=busy?"Loading...":!notice.empty()?notice:(!posts.empty()&&posts[indexPost].images>0?"M Img Z/C F/X K Menu":"Z/C Post F/X K Menu");
    lv_label_set_text(foot,hint.c_str());
}
static void ui_init() {
    unicodeFont12=mpocket_unicode_12;unicodeFont12.fallback=&mpocket_emoji_12;
    unicodeFont14=mpocket_unicode_14;unicodeFont14.fallback=&mpocket_emoji_14;
    unicodeFont16=mpocket_unicode_16;unicodeFont16.fallback=&mpocket_emoji_16;
    uiFont12=lv_font_montserrat_12;uiFont12.fallback=&unicodeFont12;
    uiFont14=lv_font_montserrat_14;uiFont14.fallback=&unicodeFont14;
    uiFont16=lv_font_montserrat_16;uiFont16.fallback=&unicodeFont16;
    lv_obj_t *screen=lv_screen_active(); lv_obj_set_style_bg_color(screen,lv_color_hex(0xf2efdf),0);
    auto panel=[&](int x,int y,int w,int h,uint32_t color){auto *o=lv_obj_create(screen);lv_obj_remove_style_all(o);lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);lv_obj_set_style_bg_color(o,lv_color_hex(color),0);lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);lv_obj_clear_flag(o,LV_OBJ_FLAG_SCROLLABLE);return o;};
    topbar=panel(12,30,296,1,0x262a28); card=panel(0,0,1,1,0xf2efdf);
    timelineBar=panel(0,0,320,24,0x563acc);postPanel=panel(0,24,320,121,0xffffff);
    avatar=panel(7,31,20,20,0xe6e2f8);lv_obj_set_style_radius(avatar,5,0);
    separator=panel(8,123,304,1,0xe7e7ef);keybar=panel(0,146,320,24,0x262a28);
    auto label=[&](int x,int y,int w,const lv_font_t *font,uint32_t color){auto *o=lv_label_create(screen);lv_obj_set_pos(o,x,y);lv_obj_set_width(o,w);lv_obj_set_style_text_font(o,font,0);lv_obj_set_style_text_color(o,lv_color_hex(color),0);return o;};
    timelineTitle=label(9,5,208,&uiFont12,0xffffff);
    timelineTab=label(150,7,160,&lv_font_montserrat_10,0xded7ff);lv_obj_set_style_text_align(timelineTab,LV_TEXT_ALIGN_RIGHT,0);
    avatarLetter=label(7,34,20,&lv_font_montserrat_10,0x563acc);lv_obj_set_style_text_align(avatarLetter,LV_TEXT_ALIGN_CENTER,0);
    accountLabel=label(33,33,275,&uiFont12,0x252437);lv_obj_set_height(accountLabel,lv_font_get_line_height(&uiFont12));lv_label_set_long_mode(accountLabel,LV_LABEL_LONG_DOT);
    postActions=label(10,129,215,&lv_font_montserrat_10,0x686779);lv_label_set_long_mode(postActions,LV_LABEL_LONG_DOT);
    threadHint=label(230,129,80,&lv_font_montserrat_10,0x686779);lv_obj_set_style_text_align(threadHint,LV_TEXT_ALIGN_RIGHT,0);lv_label_set_text(threadHint,"I Thread");
    brandMark=label(12,7,18,&uiFont16,0x7054aa);lv_label_set_text(brandMark,"m");
    brand=label(33,7,80,&uiFont16,0x262a28);
    head=label(116,11,140,&lv_font_montserrat_10,0x545b52); lv_obj_set_style_text_align(head,LV_TEXT_ALIGN_RIGHT,0); symBadge=label(262,10,50,&lv_font_montserrat_10,0x7054aa); lv_obj_set_style_text_align(symBadge,LV_TEXT_ALIGN_RIGHT,0); lv_obj_add_flag(symBadge,LV_OBJ_FLAG_HIDDEN);
    meta=label(12,39,296,&uiFont12,0x4d6551); lv_label_set_long_mode(meta,LV_LABEL_LONG_DOT);
    body=label(12,43,296,&uiFont14,0x262a28);lv_obj_set_height(body,95);lv_label_set_long_mode(body,LV_LABEL_LONG_WRAP);
    feedViewport=lv_obj_create(screen); lv_obj_remove_style_all(feedViewport);
    lv_obj_set_pos(feedViewport,33,55);lv_obj_set_size(feedViewport,274,64);
    lv_obj_set_scrollbar_mode(feedViewport,LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(feedViewport,LV_DIR_VER);
    lv_obj_remove_flag(feedViewport,LV_OBJ_FLAG_SCROLL_ELASTIC);lv_obj_remove_flag(feedViewport,LV_OBJ_FLAG_SCROLL_MOMENTUM);
    feedText=lv_label_create(feedViewport); lv_obj_set_width(feedText,274);lv_obj_set_height(feedText,LV_SIZE_CONTENT);
    lv_label_set_long_mode(feedText,LV_LABEL_LONG_WRAP);
    progress=panel(310,55,2,8,0x7054aa);
    foot=label(10,153,300,&lv_font_montserrat_10,0xf2efdf);
    lv_obj_set_height(foot,12);lv_label_set_long_mode(foot,LV_LABEL_LONG_DOT);
    choices=lv_obj_create(screen);lv_obj_remove_style_all(choices);lv_obj_set_pos(choices,12,38);lv_obj_set_size(choices,296,100);lv_obj_clear_flag(choices,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(choices,296,105);
    for(int i=0;i<6;i++) {
        auto *n=lv_label_create(choices);menuKeys[i]=n;lv_obj_set_pos(n,0,i*17);lv_obj_set_size(n,18,16);lv_label_set_text_fmt(n,"%d",i+1);lv_obj_set_style_text_font(n,&lv_font_montserrat_10,0);lv_obj_set_style_text_align(n,LV_TEXT_ALIGN_CENTER,0);lv_obj_set_style_pad_top(n,2,0);lv_obj_set_style_bg_opa(n,LV_OPA_COVER,0);
        auto *t=lv_label_create(choices);menuText[i]=t;lv_obj_set_pos(t,27,i*17+1);lv_obj_set_width(t,155);lv_obj_set_style_text_font(t,&uiFont12,0);
        auto *v=lv_label_create(choices);menuValues[i]=v;lv_obj_set_pos(v,174,i*17+2);lv_obj_set_width(v,122);lv_label_set_long_mode(v,LV_LABEL_LONG_DOT);lv_obj_set_style_text_align(v,LV_TEXT_ALIGN_RIGHT,0);lv_obj_set_style_text_font(v,&lv_font_montserrat_10,0);
    }
    qr=lv_qrcode_create(screen);lv_qrcode_set_size(qr,160);lv_qrcode_set_quiet_zone(qr,true);
    lv_qrcode_set_dark_color(qr,lv_color_black());lv_qrcode_set_light_color(qr,lv_color_white());
    lv_obj_set_pos(qr,4,4);lv_obj_add_flag(qr,LV_OBJ_FLAG_HIDDEN);
    mediaCanvas=lv_canvas_create(screen);lv_canvas_set_buffer(mediaCanvas,mediaPixels,1,1,LV_COLOR_FORMAT_RGB565);lv_obj_add_flag(mediaCanvas,LV_OBJ_FLAG_HIDDEN);
    effectCanvas=lv_canvas_create(screen);lv_canvas_set_buffer(effectCanvas,effectPixels,320,170,LV_COLOR_FORMAT_ARGB8888);lv_obj_set_pos(effectCanvas,0,0);lv_obj_add_flag(effectCanvas,LV_OBJ_FLAG_HIDDEN);lv_obj_remove_flag(effectCanvas,LV_OBJ_FLAG_CLICKABLE);
    refreshLabel=label(97,72,126,&uiFont12,0xffffff);lv_obj_set_style_bg_color(refreshLabel,lv_color_hex(0x382949),0);lv_obj_set_style_bg_opa(refreshLabel,LV_OPA_COVER,0);lv_obj_set_style_pad_all(refreshLabel,6,0);lv_obj_set_style_text_align(refreshLabel,LV_TEXT_ALIGN_CENTER,0);lv_obj_add_flag(refreshLabel,LV_OBJ_FLAG_HIDDEN);
    exitPanel=panel(30,31,260,108,0x302442);lv_obj_set_style_radius(exitPanel,8,0);lv_obj_add_flag(exitPanel,LV_OBJ_FLAG_HIDDEN);
    auto exitLabel=[&](int y,const char *text,const lv_font_t *font,uint32_t color){auto *o=lv_label_create(exitPanel);lv_obj_set_pos(o,5,y);lv_obj_set_width(o,250);lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);lv_obj_set_style_text_font(o,font,0);lv_obj_set_style_text_color(o,lv_color_hex(color),0);lv_label_set_text(o,text);};
    exitLabel(10,"ESC",&uiFont12,0xd8c9ee);exitLabel(34,"Hold 3 sec to exit",&uiFont14,0xffffff);exitLabel(56,"Release to cancel",&lv_font_montserrat_10,0xc6b5db);
    auto *track=lv_obj_create(exitPanel);lv_obj_remove_style_all(track);lv_obj_set_pos(track,10,85);lv_obj_set_size(track,240,7);lv_obj_set_style_bg_color(track,lv_color_hex(0x5b4a70),0);lv_obj_set_style_bg_opa(track,LV_OPA_COVER,0);lv_obj_set_style_radius(track,4,0);
    exitFill=lv_obj_create(exitPanel);lv_obj_remove_style_all(exitFill);lv_obj_set_pos(exitFill,10,85);lv_obj_set_size(exitFill,1,7);lv_obj_set_style_bg_color(exitFill,lv_color_hex(0xc9a1ff),0);lv_obj_set_style_bg_opa(exitFill,LV_OPA_COVER,0);lv_obj_set_style_radius(exitFill,4,0);
    draw();
}
static void requestFeed(bool append=false){
    if(busy)return;
    if(home && token.empty()){notice="L Sign in   A Access token";draw();return;}
    pendingAppend=append;
    json command={{"op","feed"},{"home",home}};
    if(append && !posts.empty())command["max_id"]=posts.back().id;
    send(command);notice=posts.empty()?"Loading timeline...":"";draw();
}
static void beginLogin(){if(busy)return;mode=Browse;notice="Preparing QR sign-in...";send({{"op","login"}});draw();}
static void cancelAuth(){nextPoll=0;send({{"op","cancel"}});}
static void beginToken(){if(mode==QR)cancelAuth();mode=TokenHelp;input.clear();notice.clear();draw();}
static void setServer(const std::string &host){send({{"op","server"},{"server",host}});notice="Saving server...";mode=Browse;draw();}
// Account-scoped views must never survive a sign-out or an account switch.
static void clearAccountViews(){
    posts.clear();savedPosts.clear();nestedPosts.clear();profileSourcePosts.clear();listItems=json::array();
    indexPost=savedIndex=nestedIndex=profileSourceIndex=listIndex=detailScroll=0;
    searchView=nestedView=threadReturnNotifications=profilePostsView=profileSourceSearch=profileReturnPost=false;
    following=followRequested=timelineOffline=endOfFeed=pendingAppend=false;
    offlineRefreshed.clear();cacheCount=0;cacheRefreshed.clear();
    selectedAccount.clear();profileDetail.clear();profileSourceTitle.clear();nestedTitle.clear();viewTitle="Search";
    input.clear();replyTarget.clear();replyVisibility.clear();editTarget.clear();editText.clear();editWarning.clear();
    mediaIndex=mediaCount=mediaWidth=mediaHeight=mediaPanX=mediaPanY=0;mediaZoom=256;std::memset(mediaPixels,0,sizeof(mediaPixels));
}
static void receive(const json &value){
    if(!value.is_object())return;
    if(value.value("id",0u)==0){
        if(!value.value("ok",false)){notice="Could not save settings.";mode=Browse;draw();}return;
    }
    if(value.value("id",0u)!=pendingID)return;
    auto op=pendingOp;busy=false;pendingOp.clear();
    if(!value.value("ok",false)){
        notice=value.value("error",std::string("Request failed."));
        if(op=="login"||op=="poll"){mode=AuthFallback;nextPoll=0;}
        else if(op=="token")mode=Token;
        else if(op=="publish")mode=Compose;
        else if(op=="search")mode=Search;
        else if(op=="account_search")mode=AccountSearch;
        else if(op=="profile_posts")mode=Profile;
        else if(op=="cache_info"||op=="clear_cache"||op=="save_prefs")mode=OfflineSettings;
        else if(op=="edit")mode=EditConfirm;
        else if(op=="delete")mode=DeleteConfirm;
        if(op=="thread")threadReturnNotifications=false;
        if(notice.find("Connection failed.")==0){offlineReturn=mode;offlineCanRetry=op=="feed";offlineRetryAppend=offlineCanRetry&&pendingAppend;mode=Offline;}
        draw();return;
    }
    if(op=="prefs"){
        auto p=value.at("prefs");server=p.value("server",std::string("mastodon.social"));
        darkTheme=p.value("dark",false);largeText=p.value("large",false);reduceAnimations=p.value("reduce_animations",false);focusMode=p.value("focus",false);cacheEnabled=p.value("cache_enabled",true);themeColor=std::clamp(p.value("color",5),0,5);
        if(value.value("authenticated",false)){token="signed-in";home=true;requestFeed();return;}
    }else if(op=="server"){
        if(value.value("unchanged",false)){input.clear();notice="Server unchanged.";}
        else{clearAccountViews();server=value.at("server");token.clear();home=false;notice.clear();}
    }else if(op=="login"||op=="poll"){
        if(value.value("fallback",false)){mode=AuthFallback;notice=value.value("message",std::string("Use an access token."));nextPoll=0;}
        else if(value.value("authenticated",false)){clearAccountViews();token="signed-in";home=true;mode=Browse;nextPoll=0;notice.clear();requestFeed();return;}
        else if(value.contains("qr")){
            if(showQR(value.at("qr"))){mode=QR;nextPoll=nowSeconds()+3;notice.clear();}
            else{cancelAuth();mode=AuthFallback;notice="Could not draw QR. Use a token.";}
        }else if(value.value("pending",false))nextPoll=nowSeconds()+std::clamp(value.value("interval",3),3,30);
    }else if(op=="token"){
        clearAccountViews();token="signed-in";home=true;mode=Browse;notice.clear();requestFeed();return;
    }else if(op=="logout"){
        clearAccountViews();token.clear();home=false;notice.clear();mode=Browse;
    }else if(op=="cache_info"){
        cacheEnabled=value.value("enabled",true);cacheCount=value.value("count",0);cacheRefreshed=value.value("refreshed",std::string());notice.clear();mode=OfflineSettings;
    }else if(op=="clear_cache"){
        cacheCount=0;cacheRefreshed.clear();if(timelineOffline){posts.clear();indexPost=0;timelineOffline=false;}notice="Cache cleared.";mode=OfflineSettings;
    }else if(op=="save_prefs"){
        cacheEnabled=!cacheEnabled;if(!cacheEnabled){cacheCount=0;cacheRefreshed.clear();if(timelineOffline){posts.clear();indexPost=0;timelineOffline=false;}}notice=cacheEnabled?"Offline cache on.":"Offline cache off.";mode=OfflineSettings;
    }else if(op=="profile_posts"){
        profileSourcePosts=posts;profileSourceIndex=indexPost;profileSourceSearch=searchView;profileSourceTitle=viewTitle;profilePostsView=true;posts.clear();indexPost=0;
        for(const auto &p:value.at("posts")){Post item{};item.id=p.at("id");item.target=p.value("target",item.id);item.title=p.at("title");item.body=p.at("body");item.acct=p.value("acct",std::string());item.accountID=p.value("account_id",std::string());item.visibility=p.value("visibility",std::string("unknown"));item.warning=p.value("warning",std::string());item.images=std::clamp(p.value("images",0),0,16);item.replies=p.value("replies",0);item.boosts=p.value("boosts",0);item.favourites=p.value("favourites",0);item.boosted=p.value("boosted",false);item.favourited=p.value("favourited",false);item.bookmarked=p.value("bookmarked",false);posts.push_back(std::move(item));}
        searchView=true;viewTitle="Profile posts";mode=Browse;notice.clear();
    }else if(op=="feed"||op=="search"||op=="thread"||op=="favourites"){
        if(op=="feed" && !pendingAppend){timelineOffline=value.value("offline",false);offlineRefreshed=value.value("refreshed",std::string());if(offlineRefreshed.size()>5)offlineRefreshed=offlineRefreshed.substr(5);}
        if(op=="search"||op=="thread"||op=="favourites"){if(op=="thread"&&searchView){nestedPosts=posts;nestedIndex=indexPost;nestedTitle=viewTitle;nestedView=true;}if(!searchView){savedPosts=posts;savedIndex=indexPost;}searchView=true;viewTitle=op=="thread"?"Thread":op=="favourites"?"Favorites":"Search";mode=Browse;input.clear();pendingAppend=false;}
        std::string selected=posts.empty()?"":posts[indexPost].id;
        int oldScroll=posts.empty()?0:posts[indexPost].scroll;
        auto data=value.at("posts");auto count=posts.size();
        // Refresh only needs warning/reveal state, not copies of post bodies.
        std::unordered_map<std::string,std::pair<std::string,bool>> oldWarnings;
        if(!pendingAppend)for(const auto &post:posts)if(post.revealed)oldWarnings.emplace(post.id,std::make_pair(post.warning,true));
        if(!pendingAppend){posts.clear();indexPost=0;endOfFeed=false;}
        for(auto &p:data){
            std::string id=p.at("id");
            if(std::none_of(posts.begin(),posts.end(),[&](const Post &post){return post.id==id;})){
                Post item{};item.title=p.at("title");item.body=p.at("body");item.id=id;item.replies=p.value("replies",0);item.boosts=p.value("boosts",0);item.favourites=p.value("favourites",0);item.target=p.value("target",id);item.acct=p.value("acct",std::string());item.visibility=p.value("visibility",std::string("public"));item.warning=p.value("warning",std::string());item.boosted=p.value("boosted",false);item.favourited=p.value("favourited",false);item.images=std::clamp(p.value("images",0),0,16);item.accountID=p.value("account_id",std::string());item.bookmarked=p.value("bookmarked",false);
                auto old=oldWarnings.find(id);if(old!=oldWarnings.end() && old->second.first==item.warning)item.revealed=old->second.second;posts.push_back(std::move(item));}
        }
        if(pendingAppend){endOfFeed=posts.size()==count;if(posts.size()>count)indexPost=count;}
        else for(size_t i=0;i<posts.size();i++)if(posts[i].id==selected){indexPost=i;posts[i].scroll=oldScroll;break;}
        if(op=="thread"){auto target=value.value("target",std::string());for(size_t i=0;i<posts.size();i++)if(posts[i].target==target){indexPost=i;break;}}
        // Keep memory bounded when paging through long timelines.
        if(posts.size()>200){int trim=posts.size()-200;posts.erase(posts.begin(),posts.begin()+trim);indexPost=std::max(0,indexPost-trim);}
        notice.clear();
    }else if(op=="image"){
        int w=value.value("width",0),h=value.value("height",0);std::string encoded=value.value("pixels",std::string());
        if(w<1||w>320||h<1||h>138||encoded.size()>120000){notice="Invalid image.";mode=Browse;draw();return;}
        size_t pos=0;unsigned acc=0,bits=0;bool invalid=false;
        for(char ch:encoded){if(ch=='=')break;int v=ch>='A'&&ch<='Z'?ch-'A':ch>='a'&&ch<='z'?ch-'a'+26:ch>='0'&&ch<='9'?ch-'0'+52:ch=='+'?62:ch=='/'?63:-1;if(v<0){invalid=true;break;}acc=(acc<<6)|v;bits+=6;if(bits>=8){bits-=8;if(pos>=sizeof(mediaPixels)){invalid=true;break;}mediaPixels[pos++]=(acc>>bits)&255;}}
        if(invalid||pos!=(size_t)w*h*2){notice="Invalid image.";mode=Browse;draw();return;}
        mediaIndex=value.value("index",0);mediaCount=value.value("count",1);mediaWidth=w;mediaHeight=h;mediaZoom=256;mediaPanX=mediaPanY=0;lv_canvas_set_buffer(mediaCanvas,mediaPixels,w,h,LV_COLOR_FORMAT_RGB565);lv_obj_set_pos(mediaCanvas,(320-w)/2,(142-h)/2);mode=ImageView;notice.clear();lv_image_set_pivot(mediaCanvas,w/2,h/2);startEffect(ImageEffect);
    }else if(op=="account_search"||op=="notifications"){
        listItems=value.value(op=="notifications"?"notifications":"accounts",json::array());listIndex=0;detailScroll=0;mode=op=="notifications"?Notifications:AccountList;notice.clear();
    }else if(op=="profile"){
        selectedAccount=value.value("account_id",std::string());detailScroll=0;following=value.value("following",false);followRequested=value.value("requested",false);
        profileDetail=value.value("name",std::string())+"\n@"+value.value("acct",std::string());
        if(value.contains("followers_count")&&value["followers_count"].is_number_integer())profileDetail+="\nFollowers: "+std::to_string(value["followers_count"].get<int>());
        if(value.contains("following_count")&&value["following_count"].is_number_integer())profileDetail+="  Following: "+std::to_string(value["following_count"].get<int>());
        if(value.contains("statuses_count")&&value["statuses_count"].is_number_integer())profileDetail+="\nPosts: "+std::to_string(value["statuses_count"].get<int>());
        profileDetail+="\n\n"+value.value("note",std::string());mode=Profile;notice.clear();
    }else if(op=="follow"||op=="unfollow"){
        following=value.value("following",false);followRequested=value.value("requested",false);notice.clear();
    }else if(op=="post_owner"){
        mode=PostMenu;notice.clear();
    }else if(op=="edit_source"){
        editText=value.value("text",std::string());editWarning=value.value("warning",std::string());input=editText;mode=EditText;notice.clear();
    }else if(op=="edit"||op=="delete"){
        editTarget.clear();input.clear();mode=Browse;notice=op=="delete"?"Post deleted.":"Post updated.";posts.clear();indexPost=0;searchView=false;requestFeed();return;
    }else if(op=="favourite"){
        auto target=value.value("target",std::string());bool liked=value.value("favourited",false);int count=value.value("favourites",0);
        for(auto &post:posts)if(post.target==target){post.favourited=liked;post.favourites=std::max(0,count);}
        if(liked&&mode==Browse&&!posts.empty()&&posts[indexPost].target==target)startEffect(LikeEffect);
        notice.clear();
    }else if(op=="bookmark"){auto target=value.value("target",std::string());bool marked=value.value("bookmarked",false);for(auto &post:posts)if(post.target==target)post.bookmarked=marked;notice=marked?"Bookmarked.":"Bookmark removed.";
    }else if(op=="boost"){
        auto target=value.value("target",std::string());bool boosted=value.value("boosted",false);int count=value.value("boosts",0);
        for(auto &post:posts)if(post.target==target){post.boosted=boosted;post.boosts=std::max(0,count);}
        if(boosted&&mode==Browse&&!posts.empty()&&posts[indexPost].target==target)startEffect(BoostEffect);
        notice=boosted?"Boosted.":"Boost removed.";
    }else if(op=="publish"){
        input.clear();replyTarget.clear();replyVisibility.clear();mode=Browse;notice="Post sent.";startEffect(PostEffect);
    }
    draw();
}
static void pump(){
    if(commandFD<0)return;
    if(!outgoing.empty()){
        ssize_t n=write(commandFD,outgoing.data(),outgoing.size());
        if(n>0)outgoing.erase(0,n);
        else if(n<0 && errno!=EAGAIN && errno!=EINTR){notice="Network helper stopped. Reopen the app.";busy=false;draw();close(commandFD);commandFD=-1;return;}
    }
    char buffer[8192];
    for(int i=0;i<64;i++){
        ssize_t n=read(responseFD,buffer,sizeof(buffer));
        if(n>0)incoming.append(buffer,n);
        else if(n==0){notice="Network helper stopped. Reopen the app.";busy=false;mode=Browse;draw();close(commandFD);commandFD=-1;return;}
        else break;
    }
    if(incoming.size()>4*1024*1024){notice="Invalid helper response.";running=false;return;}
    size_t end;
    while((end=incoming.find('\n'))!=std::string::npos){
        std::string line=incoming.substr(0,end);incoming.erase(0,end+1);
        try{receive(json::parse(line));}catch(const json::exception &){busy=false;notice="Invalid helper response.";draw();}
    }
    if(mode==QR && !busy && nextPoll>0 && nowSeconds()>=nextPoll){nextPoll=0;send({{"op","poll"}});}
}
enum {K_ESCAPE=27,K_ENTER=13,K_BACKSPACE=8,K_LEFT=256,K_RIGHT,K_UP,K_DOWN};
static void key(int k,const std::string &text="",bool repeat=false){
    bool editing=mode==Server||mode==Token||mode==Compose||mode==Search||mode==AccountSearch||mode==EditText||mode==EditWarning;
    if(repeat && !editing && k!='f' && k!='x' && !(mode==Profile && k=='a') && k!=K_UP && k!=K_DOWN)return;
    if(editing){
        if(busy)return;
        if(k==K_ESCAPE){input.clear();replyTarget.clear();replyVisibility.clear();notice.clear();mode=Browse;}
        else if(k==K_BACKSPACE && !input.empty()){size_t start=input.size()-1;while(start>0 && (input[start]&0xc0)==0x80)--start;input.erase(start);}
        else if(k==K_ENTER){
            if(mode==Server && !input.empty())setServer(input);
            else if(mode==Token && !input.empty()){send({{"op","token"},{"token",input}});input.clear();notice="Checking token...";}
            else if((mode==Search||mode==AccountSearch) && !input.empty()){send({{"op",mode==Search?"search":"account_search"},{"query",input}});notice="Searching...";}
            else if(mode==EditText && !input.empty()){editText=input;input=editWarning;mode=EditWarning;}
            else if(mode==EditWarning){editWarning=input;detailScroll=0;mode=EditConfirm;}
            else if(mode==Compose && !input.empty()){detailScroll=0;mode=Confirm;}
        }else if(!text.empty()){auto characters=[](const std::string &s){return std::count_if(s.begin(),s.end(),[](unsigned char c){return (c&0xc0)!=0x80;});};const size_t limit=mode==Token?4096:mode==Server?253:(mode==Search||mode==AccountSearch)?200:500;const size_t length=(mode==Token||mode==Server)?input.size()+text.size():characters(input)+characters(text);if(length<=limit)input+=text;}
        draw();return;
    }
    if(mode==ImageView){
        if(k==K_ESCAPE){mode=Browse;notice.clear();}
        else if(!busy&&!posts.empty()&&((k=='z'&&mediaIndex>0)||(k=='c'&&mediaIndex+1<mediaCount))){send({{"op","image"},{"target",posts[indexPost].target},{"index",mediaIndex+(k=='c'?1:-1)}});notice="Loading image...";}
        else if(!busy&&(k=='1'||k=='2'||k=='a'||k=='d'||k=='f'||k=='x')){
            effect=NoEffect;lv_obj_add_flag(effectCanvas,LV_OBJ_FLAG_HIDDEN);
            if(k=='1')mediaZoom=std::max(256,mediaZoom-128);
            if(k=='2')mediaZoom=std::min(768,mediaZoom+128);
            if(k=='a')mediaPanX+=20;
            if(k=='d')mediaPanX-=20;
            if(k=='f')mediaPanY+=20;
            if(k=='x')mediaPanY-=20;
            int limitX=std::max(0,(mediaWidth*mediaZoom/256-320)/2),limitY=std::max(0,(mediaHeight*mediaZoom/256-138)/2);
            mediaPanX=std::clamp(mediaPanX,-limitX,limitX);mediaPanY=std::clamp(mediaPanY,-limitY,limitY);
            lv_image_set_scale(mediaCanvas,mediaZoom);lv_obj_set_pos(mediaCanvas,(320-mediaWidth)/2+mediaPanX,(142-mediaHeight)/2+mediaPanY);notice.clear();
        }draw();return;
    }
    if(mode==QR){if(busy){draw();return;}if(k=='a')beginToken();else if(k==K_ESCAPE){cancelAuth();mode=Browse;notice="Sign-in cancelled.";draw();}return;}
    if(mode==AuthFallback){if(k=='1'||k=='l')beginLogin();else if(k=='2'||k=='a')beginToken();else if(k==K_ESCAPE){mode=Browse;notice.clear();draw();}return;}
    if(mode==TokenHelp){if(k==K_ENTER && !busy){mode=Token;input.clear();notice.clear();draw();}else if(k==K_ESCAPE){mode=Browse;draw();}return;}
    if(mode==AccountList||mode==Notifications){
        if(k==K_ESCAPE){mode=Browse;input.clear();}
        else if(k=='z'||k==K_LEFT){if(listIndex>0)--listIndex;detailScroll=0;notice.clear();}
        else if(k=='c'||k==K_RIGHT){if(listIndex+1<(int)listItems.size())++listIndex;detailScroll=0;notice.clear();}
        else if(k=='f'||k==K_UP)detailScroll-=12;
        else if(k=='x'||k==K_DOWN)detailScroll+=12;
        else if(k==K_ENTER&&!busy&&!listItems.empty()){
            auto item=listItems.at(listIndex);auto target=item.value(mode==AccountList?"id":"target",std::string());
            if(!target.empty()){threadReturnNotifications=mode==Notifications;if(mode==AccountList)profileReturnPost=false;send({{"op",mode==AccountList?"profile":"thread"},{"target",target}});}else notice="No post for this notification.";
        }draw();return;
    }
    if(mode==Profile){if(k==K_ESCAPE){mode=profileReturnPost?Browse:AccountList;profileReturnPost=false;input.clear();detailScroll=0;}else if(k=='a'||k==K_UP)detailScroll-=12;else if(k=='x'||k==K_DOWN)detailScroll+=12;else if(k=='f'&&!busy)send({{"op",following||followRequested?"unfollow":"follow"},{"target",selectedAccount}});else if(k=='p'&&!busy)send({{"op","profile_posts"},{"target",selectedAccount}});draw();return;}
    if(mode==QuickActions){
        if(k==K_ESCAPE){mode=Browse;notice.clear();}
        else if(!busy&&!posts.empty()){
            if(k=='1'||k=='2'||k=='3'){mode=Browse;key(k=='1'?'p':k=='2'?'v':'b');return;}
            if(k=='4'){auto &post=posts[indexPost];if(timelineOffline&&!searchView)notice="Offline: reconnect to act.";else if(token.empty())notice="Sign in to bookmark.";else{send({{"op","bookmark"},{"target",post.target},{"undo",post.bookmarked}});mode=Browse;notice="Updating bookmark...";}}
            if(k=='5'){if(profilePostsView){notice="Return to profile first.";draw();return;}auto id=posts[indexPost].accountID;if(id.empty())notice="Profile unavailable.";else{profileReturnPost=true;send({{"op","profile"},{"target",id}});mode=Browse;notice="Loading profile...";}}
        }draw();return;
    }
    if(mode==PostMenu){if(k==K_ESCAPE)mode=Browse;else if(k=='1'&&!busy){editTarget=posts[indexPost].target;send({{"op","edit_source"},{"target",editTarget}});}else if(k=='2'){editTarget=posts[indexPost].target;mode=DeleteConfirm;}draw();return;}
    if(mode==EditConfirm||mode==DeleteConfirm){if(mode==EditConfirm&&(k=='f'||k==K_UP))detailScroll-=16;else if(mode==EditConfirm&&(k=='x'||k==K_DOWN))detailScroll+=16;else if(k=='y'&&!busy){if(mode==EditConfirm)send({{"op","edit"},{"target",editTarget},{"text",editText},{"warning",editWarning}});else send({{"op","delete"},{"target",editTarget}});}else if(k=='n'||k==K_ESCAPE){mode=Browse;input.clear();}draw();return;}
    if(mode==Offline){if(k==K_ESCAPE){mode=offlineReturn;notice.clear();}else if(k=='r'&&offlineCanRetry){mode=offlineReturn;notice.clear();requestFeed(offlineRetryAppend);}draw();return;}
    if(mode==OfflineClearConfirm){if(k=='n'||k==K_ESCAPE){mode=OfflineSettings;notice.clear();}else if(k=='y'&&!busy){send({{"op","clear_cache"}});notice="Clearing...";}draw();return;}
    if(mode==OfflineSettings){if(k==K_ESCAPE){mode=Settings;notice.clear();}else if(k=='1'&&!busy){send({{"op","save_prefs"},{"cache_enabled",!cacheEnabled}});notice="Saving...";}else if(k=='2'){mode=OfflineClearConfirm;notice.clear();}draw();return;}
    if(mode==Settings){
        if(k==K_ESCAPE||k=='o')mode=Browse;
        else if(k=='1'){darkTheme=!darkTheme;savePreferences();}
        else if(k=='6'){themeColor=(themeColor+1)%6;savePreferences();}
        else if(k=='9'&&!busy){send({{"op","cache_info"}});notice="Loading offline settings...";}
        else if(k=='8'){focusMode=!focusMode;savePreferences();}
        else if(k=='7'){reduceAnimations=!reduceAnimations;if(reduceAnimations){effect=NoEffect;lv_image_set_scale(mediaCanvas,256);lv_obj_add_flag(effectCanvas,LV_OBJ_FLAG_HIDDEN);}savePreferences();}
        else if(k=='2'){largeText=!largeText;for(auto &p:posts)p.scroll=0;savePreferences();}
        else if(k=='3' && !busy)mode=ServerChoice;
        else if(k=='4')mode=Help;
        else if(k=='5' && !busy){send({{"op","logout"}});mode=Browse;notice="Signing out...";}
        else if(k=='a' && !busy)beginToken();
        draw();return;
    }
    if(mode==Help){if(k=='a' && !busy)beginToken();else if(k==K_ESCAPE||k=='h'){mode=Browse;draw();}return;}
    if(mode==ServerChoice){
        if(k==K_ESCAPE)mode=Browse;
        else if(!busy && (k=='1'||k=='2'))setServer(k=='1'?"mastodon.social":"mastodon.online");
        else if(!busy && k=='3'){input.clear();mode=Server;}
        draw();return;
    }
    if(mode==Confirm){
        if(k=='f'||k==K_UP)detailScroll-=16;else if(k=='x'||k==K_DOWN)detailScroll+=16;else if(k=='y' && !busy){json command={{"op","publish"},{"text",input}};if(!replyTarget.empty()){command["reply_to"]=replyTarget;command["visibility"]=replyVisibility;}send(command);mode=Browse;notice="Publishing...";}
        else if(k=='n'||k==K_ESCAPE){mode=Browse;input.clear();replyTarget.clear();replyVisibility.clear();notice="Post cancelled.";}
        draw();return;
    }
    if(timelineOffline && !searchView && (k=='n'||k=='p'||k=='v'||k=='b'||k=='e')){notice="Offline: reconnect to act.";draw();return;}
    if(k=='o')mode=Settings;
    else if(k=='h')mode=Help;
    else if(k==K_ESCAPE){if(threadReturnNotifications){threadReturnNotifications=false;if(nestedView){posts=std::move(nestedPosts);indexPost=std::min(nestedIndex,std::max(0,(int)posts.size()-1));viewTitle=nestedTitle;nestedView=false;}else if(searchView){posts=std::move(savedPosts);indexPost=std::min(savedIndex,std::max(0,(int)posts.size()-1));searchView=false;}mode=Notifications;notice.clear();}else if(nestedView){posts=std::move(nestedPosts);indexPost=std::min(nestedIndex,std::max(0,(int)posts.size()-1));viewTitle=nestedTitle;nestedView=false;notice.clear();}else if(profilePostsView){posts=std::move(profileSourcePosts);indexPost=std::min(profileSourceIndex,std::max(0,(int)posts.size()-1));searchView=profileSourceSearch;viewTitle=profileSourceTitle;profilePostsView=false;mode=Profile;notice.clear();}else if(searchView){posts=std::move(savedPosts);indexPost=std::min(savedIndex,std::max(0,(int)posts.size()-1));searchView=false;notice.clear();}else {notice="Hold Esc to exit.";}}
    else if(k=='s' && !busy)mode=ServerChoice;
    else if(k=='a' && !busy)beginToken();
    else if(k=='l')beginLogin();
    else if(k=='n' && !busy){if(token.empty())notice="L Sign in   A Access token";else{input.clear();replyTarget.clear();replyVisibility.clear();notice.clear();mode=Compose;}}
    else if((k=='q'||k=='/') && !busy){if(token.empty())notice="Sign in to search.";else{input.clear();notice.clear();mode=Search;}}
    else if(k=='u' && !busy){if(token.empty())notice="Sign in to search accounts.";else{input.clear();mode=AccountSearch;}}
    else if(k=='j' && !busy){if(token.empty())notice="Sign in to see notifications.";else send({{"op","notifications"}});}
    else if(k=='k' && !posts.empty()){mode=QuickActions;notice.clear();}
    else if(k=='e' && !busy && !posts.empty()){notice="Checking post owner...";send({{"op","post_owner"},{"target",posts[indexPost].target}});}
    else if(k=='i' && !busy && !posts.empty()){if(token.empty())notice="Sign in to view threads.";else send({{"op","thread"},{"target",posts[indexPost].target}});}
    else if(k=='g' && !busy){if(token.empty())notice="Sign in to view favorites.";else send({{"op","favourites"}});}
    else if(k=='w' && !posts.empty() && !posts[indexPost].warning.empty()){posts[indexPost].revealed=!posts[indexPost].revealed;posts[indexPost].scroll=0;notice.clear();}
    else if(k=='p' && !busy && !posts.empty()){auto &post=posts[indexPost];if(token.empty())notice="Sign in to reply.";else if(post.target.empty()||post.acct.empty()||(post.visibility!="public"&&post.visibility!="unlisted"&&post.visibility!="private"&&post.visibility!="direct"))notice="Cannot reply to this post.";else{replyTarget=post.target;replyVisibility=post.visibility;input="@"+post.acct+" ";notice.clear();mode=Compose;}}
    else if(k=='v' && !busy && !posts.empty()){auto &post=posts[indexPost];if(token.empty())notice="Sign in to like.";else{send({{"op","favourite"},{"target",post.target},{"undo",post.favourited}});notice="Updating like...";}}
    else if(k=='m' && !busy && !posts.empty()){auto &post=posts[indexPost];if(!post.warning.empty()&&!post.revealed)notice="Reveal content warning first.";else if(post.images==0)notice="No images in this post.";else{send({{"op","image"},{"target",post.target},{"index",0}});notice="Loading image...";}}
    else if(k=='b' && !busy && !posts.empty()){auto &post=posts[indexPost];if(token.empty())notice="Sign in to boost.";else if(post.visibility=="private"||post.visibility=="direct")notice="This post cannot be boosted.";else{send({{"op","boost"},{"target",post.target},{"undo",post.boosted}});notice="Updating boost...";}}
    else if(k=='r' && !searchView)requestFeed();
    else if(k=='z'||k==K_LEFT){if(indexPost>0){--indexPost;}notice.clear();}
    else if(k=='c'||k==K_RIGHT){if(indexPost+1<(int)posts.size()){++indexPost;}else if(!timelineOffline && !searchView && !posts.empty() && !endOfFeed)requestFeed(true);notice.clear();}
    else if(k=='f'||k==K_UP){if(!posts.empty())posts[indexPost].scroll-=lv_font_get_line_height(largeText?&uiFont16:&uiFont14);}
    else if(k=='x'||k==K_DOWN){if(!posts.empty())posts[indexPost].scroll+=lv_font_get_line_height(largeText?&uiFont16:&uiFont14);}
    draw();
}
static bool startHelper(const char *path){
    int commands[2],responses[2];
    if(pipe(commands)!=0)return false;
    if(pipe(responses)!=0){close(commands[0]);close(commands[1]);return false;}
    helperPID=fork();
    if(helperPID==0){
        dup2(commands[0],STDIN_FILENO);dup2(responses[1],STDOUT_FILENO);
        close(commands[0]);close(commands[1]);close(responses[0]);close(responses[1]);
        execl("/usr/bin/python3","python3","-I","-u",path,(char*)nullptr);_exit(127);
    }
    close(commands[0]);close(responses[1]);
    if(helperPID<0){close(commands[1]);close(responses[0]);return false;}
    commandFD=commands[1];responseFD=responses[0];
    fcntl(commandFD,F_SETFL,O_NONBLOCK);fcntl(responseFD,F_SETFL,O_NONBLOCK);
    signal(SIGPIPE,SIG_IGN);return true;
}
static void stopHelper(){
    if(commandFD>=0)close(commandFD);
    if(responseFD>=0)close(responseFD);
    if(helperPID>0){kill(helperPID,SIGTERM);waitpid(helperPID,nullptr,0);}
    commandFD=responseFD=-1;helperPID=-1;
}
#ifndef POCKET_TESTING
#include "linux_device.hpp"
int main(int argc,char **argv){
    if(argc==2 && std::string(argv[1])=="--version"){
#ifdef POCKET_TEST_BUILD
        puts("m pocket TEST 0.4.5~beta2+test3 (Cardputer Zero arm64)");
#else
        puts("M-Pocket 0.4.5~beta2 (Cardputer Zero arm64)");
#endif
        return 0;
    }
    lv_init();
    auto *display=lv_linux_fbdev_create();
    std::string fb=framebufferPath();
    if(!display || lv_linux_fbdev_set_file(display,fb.c_str())!=LV_RESULT_OK){fprintf(stderr,"Cannot open Cardputer framebuffer. Check video-group access.\n");return 1;}
    if(lv_display_get_horizontal_resolution(display)!=320 || lv_display_get_vertical_resolution(display)!=170){fprintf(stderr,"m pocket requires a 320x170 framebuffer.\n");return 1;}
    int keyboard=openKeyboard();
    if(keyboard<0){fprintf(stderr,"Cannot open Cardputer keyboard. Check input-group access.\n");return 1;}
    #ifdef POCKET_TEST_BUILD
    setenv("M_POCKET_TEST", "1", 1);
    const char *helperPath="/usr/lib/m-pocket-test/service.py";
#else
    const char *helperPath="/usr/lib/m-pocket/service.py";
#endif
    if(!startHelper(helperPath)){fprintf(stderr,"Cannot start network helper.\n");close(keyboard);return 1;}
    signal(SIGTERM,stopSignal);signal(SIGINT,stopSignal);
    ui_init();send({{"op","prefs"}});
    while(running && !stopRequested){readKeyboard(keyboard);pump();updateEffects();lv_timer_handler();usleep(5000);}
    stopHelper();close(keyboard);lv_deinit();return 0;
}
#endif
