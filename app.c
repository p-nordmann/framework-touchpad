#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <locale.h>
#include <unistd.h>
#include <limits.h>

typedef struct { int n; double step,y[64]; } Curve;
typedef struct { double left,right,bottom,top,peak; int last; } Plot;
static Curve gentle, saved, draft, previous, personal;
static Plot plot;
static char backend[PATH_MAX+32], revision[80], session[32], scroll[32];
static GtkWidget *win,*root,*stack,*graph,*speed,*input,*fine,*preset,*undo,*discard,
                 *apply,*msg,*factor,*scroll_info,*scroll_apply,*user,*caption,*health,*test;
static int pick=3, updating, dragging, near=1, busy;
static double current_factor;
static double px(int i) {return plot.left+(plot.right-plot.left)*i/plot.last;}
static double py(double v) {return plot.bottom-(plot.bottom-plot.top)*v/plot.peak;}
static double clampd(double a,double b,double v) {return fmin(b,fmax(a,v));}
static int same(Curve a,Curve b) {
    return a.n==b.n && a.step==b.step && !memcmp(a.y,b.y,sizeof(double)*a.n);
}
static void line(cairo_t *cr,double x,double y,double X,double Y) {
    cairo_move_to(cr,x,y);cairo_line_to(cr,X,Y);cairo_stroke(cr);
}
static void text_at(cairo_t *cr,double x,double y,const char *s) {
    cairo_set_source_rgb(cr,.31,.38,.43);cairo_move_to(cr,x,y);cairo_show_text(cr,s);
}
static int limit(void) {
    return near ? (int)clampd(1,draft.n-1,round(1.8/draft.step)) : draft.n-1;
}
static void render(cairo_t *cr,int w,int h) {
    cairo_set_source_rgb(cr,.986,.991,.992);cairo_paint(cr);
    if(draft.n<2 || w<160 || h<120) return;
    int last=limit();
    double xmax=last*draft.step;
    int ref=(int)clampd(1,gentle.n-1,ceil(xmax/gentle.step));
    double peak=.001;
    for(int i=0;i<=last;i++) peak=fmax(peak,draft.y[i]);
    for(int i=0;i<=ref;i++) peak=fmax(peak,gentle.y[i]);
    double scale=pow(10,floor(log10(peak)) - 1);
    plot=(Plot){56,w-32,h-38,33,dragging?plot.peak:ceil(peak*1.12/scale)*scale,last};
    char s[80];
    cairo_set_font_size(cr,12);
    text_at(cr,14,19,"Pointer speed");
    for(int i=0;i<=4;i++) {
        double v=i*plot.peak/4,y=py(v);
        cairo_set_source_rgb(cr,.86,.89,.9);cairo_set_line_width(cr,1);
        line(cr,plot.left,y,plot.right,y);
        snprintf(s,sizeof s,"%.3g",v);text_at(cr,8,y+4,s);
    }
    int ticks=last<6?last:6;
    for(int i=0;i<=ticks;i++){
        int j=(int)round((double)i*last/ticks);
        snprintf(s,sizeof s,"%.3g",draft.step*j);
        text_at(cr,px(j)-7,plot.bottom+18,s);
    }
    text_at(cr,w/2-79,h-4,"Finger speed  (units/ms)");
    cairo_set_source_rgba(cr,.04,.57,.53,.105);
    cairo_move_to(cr,plot.left,plot.bottom);
    for(int i=0;i<=last;i++)cairo_line_to(cr,px(i),py(draft.y[i]));
    cairo_line_to(cr,plot.right,plot.bottom);cairo_fill(cr);
    double dash[]={5,4};cairo_set_dash(cr,dash,2,0);
    cairo_set_source_rgb(cr,.52,.57,.63);cairo_set_line_width(cr,3);
    cairo_move_to(cr,plot.left,plot.bottom);
    for(int i=1;i<=ref;i++){
        double x=fmin(xmax,i*gentle.step);
        double v=gentle.y[i-1]+(gentle.y[i]-gentle.y[i-1])*(x/gentle.step-i+1);
        cairo_line_to(cr,plot.left+(plot.right-plot.left)*x/xmax,py(v));
    }
    cairo_stroke(cr);
    if(pick<=last) {
        cairo_set_line_width(cr,1);cairo_set_source_rgb(cr,.74,.46,.12);
        line(cr,px(pick),plot.bottom,px(pick),py(draft.y[pick]));
    }
    cairo_set_dash(cr,NULL,0,0);cairo_set_line_width(cr,2.6);
    cairo_set_source_rgb(cr,.035,.43,.41);cairo_move_to(cr,px(0),py(0));
    for(int i=1;i<=last;i++)cairo_line_to(cr,px(i),py(draft.y[i]));
    cairo_stroke(cr);
    for(int i=0;i<=last;i++){
        double x=px(i), y=py(draft.y[i]);
        cairo_set_source_rgb(cr,.035,.38,.37);cairo_arc(cr,x,y,i==pick?8:4.5,0,6.284);cairo_fill(cr);
        if(i==pick)cairo_set_source_rgb(cr,1,.69,.22);else cairo_set_source_rgb(cr,1,1,1);
        cairo_arc(cr,x,y,i==pick?5.7:2.6,0,6.284);cairo_fill(cr);
    }
}
static gboolean draw(GtkWidget *widget,cairo_t *cr,gpointer data) {
    render(cr,gtk_widget_get_allocated_width(widget),gtk_widget_get_allocated_height(widget));return FALSE;
}
static void notify(const char *s,int error) {
    gtk_label_set_text(GTK_LABEL(msg),s);
    if(error) gtk_style_context_add_class(gtk_widget_get_style_context(msg),"problem");
    else gtk_style_context_remove_class(gtk_widget_get_style_context(msg),"problem");
}
static void refresh(void){
    if(!draft.n){notify("Cannot read the built-in preset. Reinstall Framework Touchpad.",1);gtk_widget_set_sensitive(root,FALSE);return;}
    updating=1;
    pick=(int)clampd(0,draft.n-1,pick);
    if(pick>limit())near=0;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(fine),near);
    gtk_spin_button_set_range(GTK_SPIN_BUTTON(input),0,(draft.n-1)*draft.step);
    gtk_spin_button_set_increments(GTK_SPIN_BUTTON(input),draft.step,draft.step*4);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(input),pick*draft.step);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(speed),draft.y[pick]);
    gtk_widget_set_sensitive(speed,pick!=0);
    gtk_widget_set_sensitive(undo,previous.n>0);
    gtk_widget_set_visible(user,personal.n>0);
    gtk_widget_set_sensitive(discard,saved.n && !same(draft,saved));
    gtk_button_set_label(GTK_BUTTON(apply),same(draft,saved)?"Reapply to desktop":"Apply to desktop");
    char s[140];snprintf(s,sizeof s,"%s    ·    %d points    ·    %.3g step%s",
        same(draft,gentle)?"Framework Gentle":"Custom",draft.n,draft.step,same(draft,saved)?"":"    ·    Preview");
    gtk_label_set_text(GTK_LABEL(caption),s);
    gtk_widget_queue_draw(graph);updating=0;
}
static gboolean pointer(GtkWidget *g,GdkEvent *ev,gpointer which) {
    double x,y;
    if(!gdk_event_get_coords(ev,&x,&y)||!plot.last||busy||plot.last>=draft.n)return FALSE;
    if(which==NULL) {
        unsigned b=0;if(!gdk_event_get_button(ev,&b)||b!=1)return FALSE;
        int i=(int)clampd(0,plot.last,round((x-plot.left)*plot.last/(plot.right-plot.left)));
        if(hypot(px(i)-x,py(draft.y[i])-y)>16)return FALSE;
        pick=i;dragging=pick>0;
    } else if(which==(void*)1 && dragging) {
        draft.y[pick]=round(1e6*clampd(0,fmin(1000,plot.peak),plot.peak*(plot.bottom-y)/(plot.bottom-plot.top)))/1e6;
    } else if(which==(void*)2) dragging=0;
    else return FALSE;
    refresh();return TRUE;
}
static void change(GtkWidget *w,gpointer d) {
    if(updating||!draft.n)return;
    if(w==fine){near=gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(fine));if(pick>limit())pick=limit();}
    if(w==input)pick=(int)round(gtk_spin_button_get_value(GTK_SPIN_BUTTON(input))/draft.step);
    if(w==speed && pick)draft.y[pick]=gtk_spin_button_get_value(GTK_SPIN_BUTTON(speed));
    refresh();
}
static Curve readcurve(char *s) {
    Curve c={0};char *end;
    c.step=strtod(s,&end);s=end;
    while(c.n<64){double y=strtod(s,&end);if(end==s)break;c.y[c.n++]=y;s=end;}
    if(c.n<2 || !isfinite(c.step) || c.step<=0)c.n=0;
    return c;
}
static void unpack(char *s) {
    saved=previous=personal=gentle=(Curve){0};
    for(char *p=strtok(s,"\n");p;p=strtok(NULL,"\n")){
        if(!strncmp(p,"revision ",9))sscanf(p+9,"%64s",revision);
        if(!strncmp(p,"curve ",6))saved=readcurve(p+6);
        if(!strncmp(p,"gentle ",7))gentle=readcurve(p+7);
        if(!strncmp(p,"undo ",5))previous=readcurve(p+5);
        if(!strncmp(p,"personal ",9))personal=readcurve(p+9);
        if(!strncmp(p,"session ",8))sscanf(p+8,"%31s",session);
        if(!strncmp(p,"scroll ",7))sscanf(p+7,"%31s %lf",scroll,&current_factor);
    }
}
static char *run(char *action,char *a,char *b,int *ok) {
    char *args[]={"/usr/bin/python3","-I",backend,action,a,b,NULL},*out=NULL,*err=NULL;
    GError *e=NULL;int status;
    *ok=0;
    if(!g_spawn_sync(NULL,args,NULL,G_SPAWN_DEFAULT,NULL,NULL,&out,&err,&status,&e)){
        char *s=strdup(e?e->message:"Could not start the settings service.");if(e)g_error_free(e);return s;
    }
    *ok=status==0;
    char *r=strdup(*ok?out:err);g_free(out);g_free(err);
    r[strcspn(r,"\r")]=0;
    size_t n=strlen(r);while(n && r[n-1]=='\n')r[--n]=0;
    return r;
}
static void update_screen(int reset) {
    if(reset || !draft.n)draft=saved.n?saved:gentle;
    const char *status=!strcmp(session,"active")?"Pointer confirmed by libinput":
      !strcmp(session,"loaded")?"Helper loaded  ·  Apply to confirm":
      !strcmp(session,"native")?"Native GNOME settings":
      !strcmp(session,"login")?"Sign out and back in to enable the helper":
      !strcmp(session,"setup")?"Open Setup to enable the helper":"GNOME session unavailable";
    gtk_label_set_text(GTK_LABEL(health),status);
    char s[256];const char *name=!strcmp(scroll,"wsf")?"Wayland Scroll Factor":!strcmp(scroll,"bridge")?"Framework helper":"No active scroll backend";
    if(current_factor>0)snprintf(s,sizeof s,"%s    ·    Saved vertical factor %.3g×",name,current_factor);
    else snprintf(s,sizeof s,"%s    ·    Current factor unknown",name);
    gtk_label_set_text(GTK_LABEL(scroll_info),s);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(factor),current_factor>0?current_factor:.25);
    gtk_widget_set_sensitive(scroll_apply,strcmp(scroll,"off")!=0);
    refresh();
}
typedef struct {char act[24],a[128],b[4096];char *reply,*state;int ok,got;} Work;
static gboolean finish(gpointer data){
    Work *j=data;
    busy=0;gtk_widget_set_sensitive(root,TRUE);
    if(j->got){unpack(j->state);update_screen(j->ok && (!strcmp(j->act,"save")||!strcmp(j->act,"undo")||!strcmp(j->act,"state")||!strcmp(j->act,"setup")));}
    if(!j->got){notify(j->state,1);gtk_widget_set_sensitive(root,FALSE);}
    else if(!strcmp(j->act,"state"))notify(saved.n?"Drag a point vertically or edit its output speed.":"No valid curve found. Framework Gentle is ready to preview.",!saved.n);
    else if(j->ok && !strcmp(j->act,"recipes"))notify("Framework recipes installed. With Trod installed, press Ctrl+G in your terminal.",0);
    else if(j->ok && !strcmp(j->act,"export"))notify(strrchr(j->reply,'\n')?strrchr(j->reply,'\n')+1:j->reply,0);
    else notify(j->reply,!j->ok);
    free(j->state);free(j->reply);free(j);return G_SOURCE_REMOVE;
}
static gpointer worker(gpointer data){
    Work *j=data;
    if(strcmp(j->act,"state"))j->reply=run(j->act,*j->a?j->a:NULL,*j->b?j->b:NULL,&j->ok);
    else j->ok=1;
    j->state=run("state",NULL,NULL,&j->got);
    g_idle_add(finish,j);return NULL;
}
static void action(GtkWidget *w,gpointer ptr){
    if(busy)return;
    const char *act=ptr;
    if(w==preset||w==discard||w==user){
        draft=w==preset?gentle:w==user?personal:saved;
        if(w==preset){near=1;pick=3;}
        refresh();notify(w==discard?"Discarded preview.":"Preset preview only. Apply to desktop to use it.",0);return;
    }
    if(!strcmp(act,"quarter")){gtk_spin_button_set_value(GTK_SPIN_BUTTON(factor),.25);return;}
    Work *j=calloc(1,sizeof *j);if(!j)return;
    snprintf(j->act,sizeof j->act,"%s",act);
    if(w==apply||w==undo)snprintf(j->a,sizeof j->a,"%s",revision);
    if(w==apply){
        size_t used=snprintf(j->b,sizeof j->b,"%.17g",draft.step);
        for(int i=0;i<draft.n;i++)used+=snprintf(j->b+used,sizeof j->b-used," %.17g",draft.y[i]);
    }
    if(w==scroll_apply){gtk_spin_button_update(GTK_SPIN_BUTTON(factor));snprintf(j->a,sizeof j->a,"%.6g",gtk_spin_button_get_value(GTK_SPIN_BUTTON(factor)));}
    busy=1;gtk_widget_set_sensitive(root,FALSE);notify("Working…",0);
    g_thread_unref(g_thread_new("settings",worker,j));
}
static GtkWidget *pack(GtkWidget *box,GtkWidget *item,int expand){
    gtk_box_pack_start(GTK_BOX(box),item,expand,TRUE,0);return item;
}
static GtkWidget *row(GtkWidget *box,int space){return pack(box,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,space),0);}
static GtkWidget *label(GtkWidget *box,const char *s,const char *style) {
    GtkWidget *w=pack(box,gtk_label_new(s),0);
    gtk_label_set_xalign(GTK_LABEL(w),0);
    gtk_label_set_line_wrap(GTK_LABEL(w),TRUE);gtk_label_set_max_width_chars(GTK_LABEL(w),76);
    if(style)gtk_style_context_add_class(gtk_widget_get_style_context(w),style);
    return w;
}
static GtkWidget *button(GtkWidget *box,const char *s,const char *a,int primary){
    GtkWidget *w=pack(box,gtk_button_new_with_label(s),0);
    g_signal_connect(w,"clicked",G_CALLBACK(action),(gpointer)a);
    if(primary)gtk_style_context_add_class(gtk_widget_get_style_context(w),"suggested-action");
    return w;
}
static GtkWidget *spin(GtkWidget *box,double lo,double hi,double delta,int digits){
    GtkWidget *w=pack(box,gtk_spin_button_new_with_range(lo,hi,delta),0);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(w),digits);return w;
}
static GtkWidget *page(const char *id,const char *title){
    GtkWidget *p=gtk_box_new(GTK_ORIENTATION_VERTICAL,13);
    gtk_stack_add_titled(GTK_STACK(stack),p,id,title);return p;
}
static gboolean closing(GtkWidget *w,GdkEvent *ev,gpointer p){return busy;}
static void tab_changed(GtkWidget *widget,gpointer prop,gpointer data){
    const char *page=gtk_stack_get_visible_child_name(GTK_STACK(stack));
    if(!page||busy)return;
    if(!strcmp(page,"tools"))notify("Setup and export use the saved curve.",0);
    else if(!strcmp(page,"scrolling"))notify("Try a short two-finger movement in the test area.",0);
    else notify("Drag a point vertically or edit its output speed.",0);
}
static void ui(void) {
    GtkCssProvider *css=gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
      ".title {font-size: 19px;font-weight:bold;} .muted {opacity:0.80;} "
      ".problem {color:#dc631d;} .caption {font-weight:bold;} "
      ".suggested-action {background-image:none;background-color:#096963;color:white;border-color:#096963;} "
      ".suggested-action:hover {background-color:#0a7d75;} .suggested-action:disabled {opacity:0.52;}"
      ".sample {padding:16px;border:1px solid alpha(currentColor,0.22);border-radius:8px;}"
      "button {padding:6px 12px;} ",-1,NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),GTK_STYLE_PROVIDER(css),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    win=gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win),"Framework Touchpad");
    gtk_window_set_icon_name(GTK_WINDOW(win),"framework-touchpad");
    gtk_window_set_default_size(GTK_WINDOW(win),790,650);
    g_signal_connect(win,"delete-event",G_CALLBACK(closing),NULL);
    g_signal_connect(win,"destroy",G_CALLBACK(gtk_main_quit),NULL);
    root=gtk_box_new(GTK_ORIENTATION_VERTICAL,15);
    gtk_container_set_border_width(GTK_CONTAINER(root),22);
    gtk_container_add(GTK_CONTAINER(win),root);
    GtkWidget *r=row(root,12);
    GtkWidget *tabs=pack(r,gtk_stack_switcher_new(),0);
    pack(r,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0),1);
    health=label(r,"Checking session…","muted");
    stack=pack(root,gtk_stack_new(),1);
    gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(tabs),GTK_STACK(stack));
    GtkWidget *motion=page("motion","Pointer");
    r=row(motion,8);
    preset=button(r,"Load Framework Gentle","preset",0);
    user=button(r,"Load personal","personal",0);
    pack(r,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0),1);
    fine=pack(r,gtk_toggle_button_new_with_label("Zoom for text selection"),0);
    g_signal_connect(fine,"toggled",G_CALLBACK(change),NULL);
    caption=label(motion,"","caption");
    graph=pack(motion,gtk_drawing_area_new(),1);
    gtk_widget_set_size_request(graph,550,228);
    gtk_widget_add_events(graph,GDK_BUTTON_PRESS_MASK|GDK_BUTTON_RELEASE_MASK|GDK_POINTER_MOTION_MASK);
    g_signal_connect(graph,"draw",G_CALLBACK(draw),NULL);
    g_signal_connect(graph,"button-press-event",G_CALLBACK(pointer),NULL);
    g_signal_connect(graph,"motion-notify-event",G_CALLBACK(pointer),(void*)1);
    g_signal_connect(graph,"button-release-event",G_CALLBACK(pointer),(void*)2);
    r=row(motion,10);
    label(r,"Input",NULL);input=spin(r,0,10,.3,2);
    label(r,"Output",NULL);speed=spin(r,0,1000,.005,6);
    g_signal_connect(input,"value-changed",G_CALLBACK(change),NULL);
    g_signal_connect(speed,"value-changed",G_CALLBACK(change),NULL);
    pack(r,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0),1);
    label(r,"Dashed line  ·  Gentle","muted");
    test=label(motion,"Start here and select up to the comma, then stop. Try the same movement again after applying your curve.","sample");
    gtk_label_set_selectable(GTK_LABEL(test),TRUE);
    r=row(motion,8);undo=button(r,"Undo last apply","undo",0);
    discard=button(r,"Discard edits","discard",0);
    pack(r,gtk_box_new(GTK_ORIENTATION_HORIZONTAL,0),1);
    apply=button(r,"Apply to desktop","save",1);
    GtkWidget *scrolling=page("scrolling","Scrolling");
    label(scrolling,"Two-finger scrolling","title");
    scroll_info=label(scrolling,"","caption");
    label(scrolling,"Adjust vertical travel while your fingers are on the pad. A lower factor moves less content. Horizontal scrolling, pinch and scroll direction stay unchanged.",NULL);
    r=row(scrolling,10);label(r,"Vertical factor",NULL);factor=spin(r,.1,2,.05,3);
    button(r,"Use 0.25×","quarter",0);
    scroll_apply=button(r,"Apply scrolling","scroll",1);
    label(scrolling,"After you lift your fingers","title");
    label(scrolling,"Each app decides how far to coast. Compare a short flick in Files with the same flick in your browser. This control only scales finger movement.","sample");
    label(scrolling,"If scroll controls are unavailable, check Setup. With an existing WSF installation, its vertical setting may affect other touchpads too.","muted");
    label(scrolling,"Scroll test    ·    Compare how many lines a short swipe covers","caption");
    GtkWidget *sample=pack(scrolling,gtk_scrolled_window_new(NULL,NULL),1);
    gtk_widget_set_size_request(sample,300,102);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sample),GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
    GtkWidget *lines=gtk_box_new(GTK_ORIENTATION_VERTICAL,9);
    gtk_container_add(GTK_CONTAINER(sample),lines);
    gtk_container_set_border_width(GTK_CONTAINER(lines),10);
    for(int i=1;i<=80;i++){
        char sampletext[160];
        snprintf(sampletext,sizeof sampletext,"%02d     %s",i,i%5==0?"—  Pause here and reverse direction.":i%2?"Scroll a few lines, then lift your fingers.":"Slow down and aim for the next marker.");
        label(lines,sampletext,i%5==0?"caption":"muted");
    }
    GtkWidget *tools=page("tools","Setup");
    label(tools,"Desktop integration","title");
    label(tools,"On GNOME 50, Set up installs the per-user helper for the built-in PixArt 093A:1343. Sign out and back in once. If compatible native GNOME settings are available, they apply to all touchpads.",NULL);
    label(tools,"Your saved curve is kept. A missing or unreadable curve is replaced by Gentle after backing up any damaged file.","muted");
    r=row(tools,9);button(r,"Set up","setup",1);button(r,"Reload from disk","state",0);
    label(tools,"Portable setup","title");
    label(tools,"Export the saved curve, detected vertical factor, Ubuntu package and Trod recipes to a new folder in Downloads. Apply any preview edits first.",NULL);
    r=row(tools,9);button(r,"Export setup","export",0);button(r,"Install Trod recipes","recipes",0);
    label(tools,"Disable the helper","caption");
    label(tools,"Disabling keeps your curve file. Sign out and back in to unload the helper. WSF is managed separately.","muted");
    r=row(tools,9);button(r,"Disable integration","disable",0);
    msg=label(root,"","muted");gtk_label_set_selectable(GTK_LABEL(msg),TRUE);
    g_signal_connect(stack,"notify::visible-child-name",G_CALLBACK(tab_changed),NULL);
    gtk_widget_show_all(win);
    action(NULL,"state");
}
int main(int argc,char **argv){
    ssize_t n=readlink("/proc/self/exe",backend,PATH_MAX);
    if(n<=0||n>=PATH_MAX)return 1;
    backend[n]=0;strcpy(strrchr(backend,'/')+1,"control.py");
    if(argc>1 && strcmp(argv[1],"--render-test")==0){
        int ok;char *data=run("state",NULL,NULL,&ok);if(!ok){puts(data);return 1;}
        unpack(data);free(data);draft=gentle;if(draft.n!=34||draft.y[3]!=.31392||draft.step!=.30)return 1;
        cairo_surface_t *s=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,750,270);
        cairo_t *cr=cairo_create(s);
        if(argc>2)near=0;
        render(cr,750,270);cairo_destroy(cr);int ret=cairo_surface_write_to_png(s,"graph.png");cairo_surface_destroy(s);return ret;
    }
    g_set_prgname("framework-touchpad");g_set_application_name("Framework Touchpad");
    if(!gtk_init_check(&argc,&argv)){fprintf(stderr,"Open Framework Touchpad in a graphical session.\n");return 1;}
    setlocale(LC_NUMERIC,"C");
    ui();gtk_main();return 0;
}
