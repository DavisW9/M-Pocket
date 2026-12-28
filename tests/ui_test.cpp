#define POCKET_TESTING 1
#include "../src/ui.cpp"
#include <cassert>
#include <fstream>
#include <filesystem>
#include "../src/keyboard_text.hpp"
static uint32_t clockMs=0;
static void response(const json &fields){auto v=fields;v["id"]=pendingID;v["ok"]=true;receive(v);}
int main(int argc,char **argv){
    assert(typedCharacter(215,false,false,false)=='.');
    assert(typedCharacter(195,false,false,false)=='_');
    assert(typedCharacter(91,false,false,true)=='.');
    assert(typedCharacter(30,true,false,false)=='A');
    assert(typedCharacter(16,false,false,false)=='q');
    assert(typedCharacter(11,true,false,false)==')');
    lv_init();lv_tick_set_cb([](){return clockMs;});auto *d=lv_display_create(320,170);
    static unsigned char pixels[320*170*2];
    lv_display_set_buffers(d,pixels,nullptr,sizeof(pixels),LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(d,[](lv_display_t *display,const lv_area_t *,uint8_t *){lv_display_flush_ready(display);});
    ui_init();
    lv_font_glyph_dsc_t unicodeGlyph{};assert(lv_font_get_glyph_dsc(&uiFont12,&unicodeGlyph,0x10303,0));assert(lv_font_get_glyph_dsc(&uiFont14,&unicodeGlyph,0x1553,0));assert(lv_font_get_glyph_dsc(&uiFont16,&unicodeGlyph,0x10335,0));
    // Common emoji must resolve to real fallback glyphs at all text sizes.
    for(const lv_font_t *font:{&uiFont12,&uiFont14,&uiFont16})for(uint32_t cp:{0x1f389u,0x1f49cu,0x1f5bcu,0x1f973u,0x1f600u}){
        lv_font_glyph_dsc_t glyph{};assert(lv_font_get_glyph_dsc(font,&glyph,cp,0));assert(!glyph.is_placeholder && glyph.box_w>0 && glyph.box_h>0);
    }
    mode=Browse;running=true;escapePress();clockMs+=1500;updateEffects();lv_obj_update_layout(lv_screen_active());assert(running&&escapeHeld&&lv_obj_get_width(exitFill)==120);escapeRelease();assert(running&&!escapeHeld&&lv_obj_has_flag(exitPanel,LV_OBJ_FLAG_HIDDEN));
    escapePress();clockMs+=3000;updateEffects();assert(!running);running=true;cancelEscape();
    startEffect(LikeEffect);updateEffects();assert(!lv_obj_has_flag(effectCanvas,LV_OBJ_FLAG_HIDDEN));clockMs+=900;updateEffects();assert(effect==NoEffect&&lv_obj_has_flag(effectCanvas,LV_OBJ_FLAG_HIDDEN));
    startEffect(BoostEffect);updateEffects();assert(effect==BoostEffect);clockMs+=1100;updateEffects();assert(effect==NoEffect);
    posts={{"Mira @mira@example.org","A sample post.","123",0,2,3,4}};token="test";mode=Browse;
    posts[0].target="123";posts[0].images=2;posts[0].warning="Sensitive";posts[0].revealed=false;key('m');assert(!busy&&notice=="Reveal content warning first.");posts[0].revealed=true;key('m');assert(busy&&pendingOp=="image");response({{"width",2},{"height",1},{"pixels","APgA+A=="},{"index",0},{"count",2}});assert(mode==ImageView&&mediaPixels[1]==0xf8);key('c');assert(busy&&pendingOp=="image");response({{"width",1},{"height",1},{"pixels","H/A="},{"index",1},{"count",2}});assert(mode==ImageView&&mediaIndex==1);key(K_ESCAPE);assert(mode==Browse);posts[0].warning.clear();notice.clear();
    for(bool theme:{false,true}){darkTheme=theme;draw();lv_obj_update_layout(lv_screen_active());
        assert(!lv_obj_has_flag(timelineBar,LV_OBJ_FLAG_HIDDEN));assert(lv_obj_get_width(feedViewport)==274 && lv_obj_get_height(feedViewport)==64);
        assert(std::string(lv_label_get_text(postActions)).find("Replies 2")!=std::string::npos);
        assert(std::string(lv_label_get_text(timelineTab)).find("T switch")==std::string::npos);
        assert(!lv_obj_has_flag(threadHint,LV_OBJ_FLAG_HIDDEN));assert(std::string(lv_label_get_text(threadHint))=="I Thread");}
    // Long names and handles must stay above post text, in both reading layouts.
    const auto shortTitle=posts[0].title;
    posts[0].title="A very long display name with emoji :example: @a-long-handle@example.social";
    for(bool focused:{false,true})for(bool large:{false,true}){
        focusMode=focused;largeText=large;draw();lv_obj_update_layout(lv_screen_active());
        assert(lv_obj_get_height(accountLabel)==lv_font_get_line_height(&uiFont12));
        assert(lv_obj_get_y(accountLabel)+lv_obj_get_height(accountLabel)<=lv_obj_get_y(feedViewport));
        assert(lv_obj_get_y(feedViewport)+lv_obj_get_height(feedViewport)<=146);
        assert(lv_label_get_long_mode(accountLabel)==LV_LABEL_LONG_DOT);
    }
    posts[0].title=shortTitle;focusMode=false;largeText=false;draw();
    mode=Settings;draw();assert(lv_obj_has_flag(timelineBar,LV_OBJ_FLAG_HIDDEN));
    key('7');assert(reduceAnimations);assert(std::string(lv_label_get_text(foot)).find("Reduced")!=std::string::npos);startEffect(PostEffect);assert(effect==NoEffect);key('7');assert(!reduceAnimations);
    mode=Browse;send({{"op","feed"}});receive({{"id",pendingID},{"ok",false},{"status",0},{"error","Connection failed. Check Wi-Fi and try again."}});assert(mode==Offline);key(K_ESCAPE);assert(mode==Browse);
    startEffect(PostEffect);assert(effect==PostEffect);clockMs+=1100;updateEffects();assert(effect==NoEffect);
    posts.clear();token.clear();mode=Browse;darkTheme=false;draw();
    home=true;key('t');assert(home && !busy);home=false;
    auto capture=[&](const char *name){if(argc>2){lv_refr_now(d);std::ofstream out(std::string(argv[2])+"/"+name+".rgb565",std::ios::binary);out.write((char*)pixels,sizeof(pixels));}};
    capture("welcome");
    token="sample";posts={{"Federico Viticci :ticciseal: @viticci@macstories.net","A long account name must not overlap the post below.","123",0}};indexPost=0;
    focusMode=false;largeText=true;draw();capture("long-account");
    focusMode=true;draw();capture("long-account-focus");
    posts[0].title="Mira 😀 @mira@example.social";posts[0].body="A little museum 🎉✨ 🖼️ 💜";focusMode=false;draw();capture("emoji-feed");
    focusMode=false;largeText=false;posts.clear();token.clear();draw();
    assert(mode==Browse);key('o');assert(mode==Settings);key('1');assert(darkTheme);key('2');assert(largeText);
    capture("settings-dark");key('4');assert(mode==Help);key(K_ESCAPE);key('s');key('3');assert(mode==Server);key('a',"a");key(K_ESCAPE);assert(server=="mastodon.social");
    token="signed-in";home=true;posts={{"Existing","Keep this post","5",0}};indexPost=0;timelineOffline=true;
    setServer("mastodon.social");response({{"server","mastodon.social"},{"unchanged",true}});
    assert(token=="signed-in"&&home&&timelineOffline&&posts.size()==1&&posts[0].id=="5");
    timelineOffline=false;std::string longText;for(int i=0;i<150;i++)longText+="Line café, enough words to wrap.\n";
    posts={{"First",longText,"500",0},{"Second","Short","499",0}};indexPost=0;mode=Browse;draw();
    for(int i=0;i<1000;i++)key('x',"",true);
    int maximum=std::max(0,(int)lv_obj_get_height(feedText)-(int)lv_obj_get_height(feedViewport));
    assert(posts[0].scroll==maximum && maximum>1000);
    key('c');key('z');assert(posts[0].scroll==maximum);
    key('o');key('2');assert(posts[0].scroll==0);key(K_ESCAPE);
    key('x');int scroll=posts[0].scroll;key('r');assert(busy);
    response({{"posts",json::array({{{"id","500"},{"title","First"},{"body",longText}},{{"id","499"},{"title","Second"},{"body","Short"}}})}});
    assert(posts[0].scroll==scroll && !busy);
    key('c');key('c');assert(pendingAppend && busy);
    response({{"posts",json::array({{{"id","499"},{"title","Second"},{"body","Short"}},{{"id","498"},{"title","Third"},{"body","More"}}})}});
    assert(posts.size()==3 && indexPost==2);
    key('c');response({{"posts",json::array()}});assert(endOfFeed);
    // Content warnings stay hidden until revealed, and retain their state on refresh.
    posts={{"Mira @mira@example.social","Secret words","88",0}};indexPost=0;mode=Browse;
    posts[0].target="88";posts[0].acct="mira@example.social";posts[0].visibility="private";posts[0].warning="Spoiler";draw();
    assert(std::string(lv_label_get_text(feedText)).find("Secret words")==std::string::npos);
    key('w');assert(std::string(lv_label_get_text(feedText)).find("Secret words")!=std::string::npos);
    key('p');assert(mode==Compose && replyTarget=="88" && replyVisibility=="private" && input=="@mira@example.social ");
    key('h',"hi");key(K_ENTER);assert(mode==Confirm);outgoing.clear();key('y');
    {auto sent=json::parse(outgoing.substr(0,outgoing.find('\n')));assert(sent["reply_to"]=="88" && sent["visibility"]=="private");}
    response({{"published",true}});assert(replyTarget.empty() && mode==Browse);
    key('b');assert(notice=="This post cannot be boosted.");
    posts[0].visibility="public";outgoing.clear();key('b');assert(busy);
    {auto sent=json::parse(outgoing.substr(0,outgoing.find('\n')));assert(sent["target"]=="88" && !sent["undo"].get<bool>());}
    response({{"target","88"},{"boosted",true},{"boosts",5}});assert(posts[0].boosted && posts[0].boosts==5);
    outgoing.clear();key('q');assert(mode==Search);key('c',"cats");key(K_ENTER);assert(pendingOp=="search");
    response({{"posts",json::array({{{"id","77"},{"target","77"},{"title","Result"},{"body","Found"}}})}});
    assert(searchView && posts.size()==1 && posts[0].id=="77");key(K_ESCAPE);assert(!searchView && posts[0].id=="88");
    key('n');key('a',"draft");key(K_ENTER);assert(mode==Confirm);key(K_ESCAPE);assert(input.empty() && mode==Browse);
    key('o');key('5');response({{"signed_out",true}});assert(token.empty() && posts.empty());
    key('l');response({{"qr","https://pocket-mastodon-callback.davforge.workers.dev/s/"+std::string(64,'a')}});assert(mode==QR && nextPoll>0);capture("qr");
    // A pending poll may already be finishing sign-in; do not claim cancellation mid-request.
    send({{"op","poll"}});outgoing.clear();key(K_ESCAPE);assert(mode==QR&&busy&&pendingOp=="poll"&&outgoing.empty());
    key('a');assert(mode==QR&&busy&&outgoing.empty());response({{"pending",true},{"interval",3}});assert(mode==QR&&!busy);
    key('a');assert(mode==TokenHelp);response(json::object());key(K_ENTER);assert(mode==Token);
    key('a',"sensitive-token");draw();assert(std::string(lv_label_get_text(body)).find("sensitive-token")==std::string::npos);
    key(K_ENTER);assert(input.empty());response({{"authenticated",true}});assert(home && !token.empty() && pendingOp=="feed");
    response({{"posts",json::array()}});assert(!busy);
    // v0.3 navigation, nested thread restore, account management and themes.
    token="signed-in";home=true;mode=Browse;searchView=false;nestedView=false;busy=false;notice.clear();
    posts={{"Me @me","Post","90",0}};posts[0].target="90";indexPost=0;
    key('g');assert(pendingOp=="favourites");response({{"posts",json::array({{{"id","80"},{"target","80"},{"title","Liked"},{"body","Saved"}}})}});
    assert(searchView&&viewTitle=="Favorites"&&posts[0].id=="80");
    key('i');assert(pendingOp=="thread");response({{"target","80"},{"posts",json::array({{{"id","79"},{"target","79"},{"title","Parent"},{"body","Hi"}},{{"id","80"},{"target","80"},{"title","Liked"},{"body","Saved"}}})}});
    assert(nestedView&&indexPost==1);
    key(K_ESCAPE);assert(viewTitle=="Favorites"&&posts[0].id=="80");key(K_ESCAPE);assert(!searchView&&posts[0].id=="90");
    key('u');assert(mode==AccountSearch);key('a',"alice");key(K_ENTER);assert(pendingOp=="account_search");
    response({{"accounts",json::array({{{"id","12"},{"name","Alice"},{"acct","alice"},{"note","Hello"}}})}});assert(mode==AccountList);
    key(K_ENTER);assert(pendingOp=="profile");response({{"account_id","12"},{"name","Alice"},{"acct","alice"},{"note","Hello"},{"following",false},{"followers_count",23},{"following_count",8},{"statuses_count",42}});assert(mode==Profile&&profileDetail.find("Followers: 23")!=std::string::npos&&profileDetail.find("Posts: 42")!=std::string::npos);
    profileDetail="Alice\n"+std::string(600,'a');detailScroll=0;draw();key('x');assert(detailScroll>0);key('a');assert(detailScroll==0);
    key('f');assert(pendingOp=="follow");response({{"following",true}});assert(following);key(K_ESCAPE);key(K_ESCAPE);assert(mode==Browse);
    key('j');assert(pendingOp=="notifications");response({{"notifications",json::array({{{"account","alice"},{"type","mention"},{"body","Hello"},{"target","90"}}})}});assert(mode==Notifications);key(K_ESCAPE);
    key('e');assert(pendingOp=="post_owner");response({{"owner",true}});assert(mode==PostMenu);key('1');assert(pendingOp=="edit_source");response({{"text","hello"},{"warning","cw"}});assert(mode==EditText);key(K_ENTER);assert(mode==EditWarning);key(K_ENTER);assert(mode==EditConfirm);key('n');assert(mode==Browse);
    key('e');response({{"owner",true}});key('2');assert(mode==DeleteConfirm);outgoing.clear();key('n');assert(outgoing.empty());
    key('o');for(bool dark:{false,true}){darkTheme=dark;for(int i=0;i<6;i++){int before=themeColor;key('6');assert(themeColor==(before+1)%6);assert(lv_color_to_u32(lv_obj_get_style_bg_color(keybar,LV_PART_MAIN))==lv_color_to_u32(lv_color_hex(dark?themeDarkPanels[themeColor]:themeAccents[themeColor])));}}key(K_ESCAPE);
    if(argc>1){
        outgoing.clear();incoming.clear();busy=false;
        char tmp[]="/tmp/m-pocket-ipc-XXXXXX";char *directory=mkdtemp(tmp);assert(directory);
        const char *old=getenv("XDG_CONFIG_HOME");std::string oldValue=old?old:"";
        setenv("XDG_CONFIG_HOME",directory,1);
        assert(startHelper(argv[1]));
        auto wait=[&](){double deadline=nowSeconds()+5;while(busy && nowSeconds()<deadline){pump();usleep(10000);}assert(!busy && commandFD>=0);};
        send({{"op","prefs"}});wait();assert(!darkTheme && !largeText);
        darkTheme=true;largeText=true;savePreferences();send({{"op","prefs"}});wait();assert(darkTheme && largeText);
        setServer("example.social");wait();assert(server=="example.social");
        stopHelper();assert(startHelper(argv[1]));send({{"op","prefs"}});wait();assert(server=="example.social" && darkTheme && largeText);
        stopHelper();std::filesystem::remove_all(directory);
        if(old)setenv("XDG_CONFIG_HOME",oldValue.c_str(),1);else unsetenv("XDG_CONFIG_HOME");
        puts("Real helper IPC and settings persistence across restart passed.");
    }
    // Offline actions stay local; focus and quick actions remain keyboard-accessible.
    token="signed-in";home=true;mode=Browse;searchView=false;busy=false;timelineOffline=true;
    posts={{"A","Cached","123",0},{"B","Cached","122",0}};posts[0].target="123";posts[0].accountID="7";indexPost=0;offlineRefreshed="11-27 10:15";outgoing.clear();draw();
    assert(std::string(lv_label_get_text(timelineTitle)).find("Offline")!=std::string::npos);
    key('v');assert(outgoing.empty() && !busy);key('k');assert(mode==QuickActions);key('4');assert(!busy);key(K_ESCAPE);
    key('o');bool oldFocus=focusMode;key('8');assert(focusMode!=oldFocus);key(K_ESCAPE);draw();assert(lv_obj_get_height(feedViewport)==(focusMode?138-(33+lv_font_get_line_height(&uiFont12)+3):64));capture("focus-offline");
    mode=ImageView;mediaWidth=320;mediaHeight=138;mediaZoom=256;mediaPanX=mediaPanY=0;busy=false;
    lv_canvas_set_buffer(mediaCanvas,mediaPixels,320,138,LV_COLOR_FORMAT_RGB565);lv_image_set_pivot(mediaCanvas,160,69);draw();
    key('2');assert(mediaZoom==384);capture("image-zoom");key('d');assert(mediaPanX==-20);key('1');assert(mediaZoom==256&&mediaPanX==0);key(K_ESCAPE);assert(mode==Browse);
    // Profile posts return to the same profile, then the original timeline.
    token="signed-in";home=true;mode=Profile;searchView=false;profilePostsView=false;busy=false;largeText=true;
    selectedAccount="12";profileReturnPost=true;profileDetail="Alice\n@alice\nFollowers: 23";
    posts={{"Original","Long post","500",0}};posts[0].scroll=8;indexPost=0;draw();
    assert(lv_obj_get_style_text_font(feedText,LV_PART_MAIN)==&uiFont16);capture("profile-accessible");
    key('p');assert(pendingOp=="profile_posts");response({{"posts",json::array({{{"id","45"},{"target","45"},{"title","Alice"},{"body","Hello"}}})}});
    assert(profilePostsView&&viewTitle=="Profile posts"&&posts[0].id=="45");key(K_ESCAPE);
    assert(mode==Profile&&!profilePostsView&&posts[0].id=="500"&&profileDetail.find("Followers: 23")!=std::string::npos);
    // Offline management confirms deletion and preserves preferences.
    mode=Settings;busy=false;notice.clear();draw();capture("settings-offline-hint");key('9');assert(pendingOp=="cache_info");
    response({{"enabled",true},{"count",2},{"refreshed","2026-12-22 10:00"}});assert(mode==OfflineSettings&&cacheCount==2);capture("offline-settings");
    key('2');assert(mode==OfflineClearConfirm);outgoing.clear();key('n');assert(mode==OfflineSettings&&outgoing.empty());
    key('2');key('y');assert(pendingOp=="clear_cache");response({{"cleared",true}});assert(mode==OfflineSettings&&cacheCount==0);
    key('1');assert(pendingOp=="save_prefs");response(json::object());assert(!cacheEnabled);key(K_ESCAPE);assert(mode==Settings);
    // Network errors must not misleadingly retry an unrelated action.
    busy=false;mode=Search;send({{"op","search"},{"query","cats"}});
    receive({{"id",pendingID},{"ok",false},{"status",0},{"error","Connection failed. Check Wi-Fi and try again."}});
    assert(mode==Offline&&!offlineCanRetry);outgoing.clear();key('r');assert(mode==Offline&&outgoing.empty());key(K_ESCAPE);assert(mode==Search);
    mode=Browse;busy=false;send({{"op","feed"}});receive({{"id",pendingID},{"ok",false},{"status",0},{"error","Connection failed. Check Wi-Fi and try again."}});
    assert(mode==Offline&&offlineCanRetry);outgoing.clear();key('r');assert(mode==Browse&&busy&&pendingOp=="feed");response({{"posts",json::array()}});
    // Retrying a failed older-page request must keep its cursor and selection.
    mode=Browse;busy=false;home=true;token="test";posts={{"Recent","A","100",0},{"Older","B","99",0}};indexPost=1;searchView=false;endOfFeed=false;outgoing.clear();
    requestFeed(true);receive({{"id",pendingID},{"ok",false},{"status",0},{"error","Connection failed. Check Wi-Fi and try again."}});
    assert(mode==Offline&&offlineCanRetry&&offlineRetryAppend&&indexPost==1);outgoing.clear();key('r');
    assert(mode==Browse&&busy&&pendingAppend&&indexPost==1&&outgoing.find("\"max_id\":\"99\"")!=std::string::npos);
    response({{"posts",json::array({{{"id","98"},{"title","Next"},{"body","C"}}})}});assert(posts.size()==3&&posts[2].id=="98");
    // Character limits count Unicode code points for post text, not UTF-8 bytes.
    mode=Compose;busy=false;input.clear();for(int i=0;i<500;i++)key('a',"é");assert(input.size()==1000);key('a',"é");assert(input.size()==1000);key(K_BACKSPACE);assert(input.size()==998);
    // Online search results do not erase the underlying cached timeline state.
    mode=Browse;busy=false;home=true;token="test";timelineOffline=true;searchView=false;posts={{"Cached","Saved","5",0}};indexPost=0;
    key('q');key('a',"cats");key(K_ENTER);response({{"posts",json::array({{{"id","8"},{"target","8"},{"title","Found"},{"body","Online"}}})}});
    assert(searchView&&timelineOffline);key(K_ESCAPE);assert(!searchView&&timelineOffline&&posts[0].id=="5");
    // Long draft and edit reviews scroll through their complete content at 320x170.
    input=std::string(450,'a')+" END OF POST";mode=Confirm;detailScroll=0;busy=false;draw();lv_obj_update_layout(lv_screen_active());
    assert(lv_obj_get_width(feedViewport)<=320 && lv_obj_get_height(feedViewport)<=170);
    assert(std::string(lv_label_get_text(feedText)).find("END OF POST")!=std::string::npos);
    for(int i=0;i<100;i++)key('x');assert(detailScroll>0);
    assert(lv_obj_get_scroll_y(feedViewport)>0);key('f');assert(lv_obj_get_scroll_y(feedViewport)<detailScroll+16);
    outgoing.clear();key('y');assert(busy&&pendingOp=="publish");response({{"published",true}});
    editText=std::string(450,'b')+" EDIT END";editWarning="Warning";editTarget="123";mode=EditConfirm;detailScroll=0;busy=false;draw();lv_obj_update_layout(lv_screen_active());
    assert(std::string(lv_label_get_text(feedText)).find("EDIT END")!=std::string::npos);
    for(int i=0;i<100;i++)key('x');assert(lv_obj_get_scroll_y(feedViewport)>0);
    outgoing.clear();key('n');assert(mode==Browse&&!busy&&outgoing.empty());
    mode=EditConfirm;detailScroll=0;draw();key('y');assert(busy&&pendingOp=="edit");
    // Changing accounts must discard nested views, drafts and cached UI content.
    auto seedOldAccount=[&](){
        busy=false;mode=Browse;token="signed-in";home=true;searchView=nestedView=profilePostsView=true;
        threadReturnNotifications=profileReturnPost=timelineOffline=true;
        posts={{"Old","Private","1",0}};savedPosts=posts;nestedPosts=posts;profileSourcePosts=posts;
        listItems=json::array({{{"account","old"}}});selectedAccount="old";profileDetail="Old profile";
        input="old draft";editText="old edit";replyTarget="1";mediaPixels[0]=255;
    };
    auto assertAccountCleared=[&](){
        assert(posts.empty()&&savedPosts.empty()&&nestedPosts.empty()&&profileSourcePosts.empty()&&listItems.empty());
        assert(!searchView&&!nestedView&&!profilePostsView&&!threadReturnNotifications&&!profileReturnPost&&!timelineOffline);
        assert(selectedAccount.empty()&&profileDetail.empty()&&input.empty()&&editText.empty()&&replyTarget.empty()&&mediaPixels[0]==0);
    };
    seedOldAccount();send({{"op","logout"}});response({{"signed_out",true}});assertAccountCleared();assert(token.empty()&&!home);
    seedOldAccount();setServer("example.social");response({{"server","example.social"}});assertAccountCleared();assert(token.empty()&&!home);
    seedOldAccount();send({{"op","token"}});response({{"authenticated",true}});assertAccountCleared();assert(token=="signed-in"&&home&&busy&&pendingOp=="feed");
    lv_deinit();puts("UI tests passed: settings, scroll bounds, paging, refresh, QR fallback, masking, compose cancel, sign-out.");
}
