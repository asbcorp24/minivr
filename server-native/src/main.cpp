#include <utility>
#include <map>
#include <cctype>
#include "live.h"
#include <httplib.h>
#include <nlohmann/json.hpp>
#include <sqlite3.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/evp.h>
#include <openssl/crypto.h>
#ifdef _WIN32
#include <bcrypt/bcrypt.h>
#else
#include <crypt.h>
#endif
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <chrono>
#include <regex>
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <thread>
using J=nlohmann::json;
namespace fs=std::filesystem;
using I=long long;
static I now(){return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();}
static std::string hex(const unsigned char* p,size_t n){std::string s;for(size_t i=0;i<n;i++){s+="0123456789abcdef"[p[i]>>4];s+="0123456789abcdef"[p[i]&15];}return s;}
static std::string randomToken(size_t n=32){std::vector<unsigned char> b(n);if(RAND_bytes(b.data(),int(n))!=1)throw std::runtime_error("random generator failed");return hex(b.data(),n);}
static std::string hash(const std::string& s){unsigned char b[SHA256_DIGEST_LENGTH];SHA256(reinterpret_cast<const unsigned char*>(s.data()),s.size(),b);return hex(b,sizeof b);}
static bool unhex(const std::string& s,std::vector<unsigned char>& out){
 if(s.size()%2)return false;out.clear();out.reserve(s.size()/2);
 auto digit=[](char c)->int{if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1;};
 for(size_t i=0;i<s.size();i+=2){int a=digit(s[i]),b=digit(s[i+1]);if(a<0||b<0)return false;out.push_back(static_cast<unsigned char>((a<<4)|b));}return true;
}
static bool verifyPassword(const std::string& password,const std::string& encoded){
 if(encoded.rfind("pbkdf2_sha256$",0)==0){
  const auto a=encoded.find('
struct Error:std::runtime_error{int status;Error(int s,std::string m):runtime_error(std::move(m)),status(s){}};
static void check(bool ok,std::string msg="Invalid request",int status=400){if(!ok)throw Error(status,msg);}
static J parse(const std::string&s,J fallback){auto j=J::parse(s,nullptr,false);return j.is_discarded()?fallback:j;}
static std::string str(const J&j){return j.is_string()?j.get<std::string>():"";}
static I integer(const J&j){check(j.is_number_integer(),"Integer expected");return j.get<I>();}
static double num(const J&j){check(j.is_number(),"Number expected");double v=j.get<double>();check(std::isfinite(v));return v;}
static std::string read(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("Cannot read "+p.string());return {std::istreambuf_iterator<char>(f),{}};}
struct DB{
 sqlite3* p=nullptr;
 explicit DB(const std::string&name){if(sqlite3_open_v2(name.c_str(),&p,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_FULLMUTEX,nullptr)!=SQLITE_OK)throw std::runtime_error("Cannot open SQLite");sqlite3_busy_timeout(p,5000);exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;");}
 ~DB(){sqlite3_close(p);}
 void exec(const std::string&s){char*err=nullptr;if(sqlite3_exec(p,s.c_str(),nullptr,nullptr,&err)!=SQLITE_OK){std::string m=err?err:"SQLite error";sqlite3_free(err);throw std::runtime_error(m);}}
 J query(const std::string&s,J args=J::array()){
  sqlite3_stmt* raw=nullptr;if(sqlite3_prepare_v2(p,s.c_str(),-1,&raw,nullptr)!=SQLITE_OK)throw std::runtime_error(sqlite3_errmsg(p));
  std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> q(raw,sqlite3_finalize);
  int i=0;for(const auto&a:args){++i;int rc;if(a.is_null())rc=sqlite3_bind_null(raw,i);else if(a.is_number_integer())rc=sqlite3_bind_int64(raw,i,a.get<I>());else if(a.is_number())rc=sqlite3_bind_double(raw,i,a.get<double>());else{auto v=a.is_string()?str(a):a.dump();rc=sqlite3_bind_text(raw,i,v.c_str(),int(v.size()),SQLITE_TRANSIENT);}if(rc!=SQLITE_OK)throw std::runtime_error("SQLite bind");}
  J out=J::array();int rc;while((rc=sqlite3_step(raw))==SQLITE_ROW){J row=J::object();for(int c=0;c<sqlite3_column_count(raw);c++){std::string k=sqlite3_column_name(raw,c);switch(sqlite3_column_type(raw,c)){case SQLITE_INTEGER:row[k]=sqlite3_column_int64(raw,c);break;case SQLITE_FLOAT:row[k]=sqlite3_column_double(raw,c);break;case SQLITE_NULL:row[k]=nullptr;break;default:row[k]=reinterpret_cast<const char*>(sqlite3_column_text(raw,c));}}out.push_back(row);}if(rc!=SQLITE_DONE)throw std::runtime_error(sqlite3_errmsg(p));return out;
 }
 J one(const std::string&s,J a=J::array()){auto r=query(s,a);return r.empty()?J(nullptr):r[0];}
 struct Tx{DB&d;bool done=false;explicit Tx(DB&x):d(x){d.exec("BEGIN IMMEDIATE");}void commit(){d.exec("COMMIT");done=true;}~Tx(){if(!done)try{d.exec("ROLLBACK");}catch(...){}}};
};
static bool lan(const std::string&ip){int a,b,c,d;char extra;if(sscanf(ip.c_str(),"%d.%d.%d.%d%c",&a,&b,&c,&d,&extra)!=4)return ip=="::1";return a==10||a==127||(a==192&&b==168)||(a==172&&b>=16&&b<=31);}
static std::string cookie(const httplib::Request&r,const std::string&name){auto s=r.get_header_value("Cookie");std::regex re("(?:^|; *)"+name+"=([a-f0-9]{64})(?:;|$)");std::smatch m;return std::regex_search(s,m,re)?m[1].str():"";}
static std::string credential(const httplib::Request&r){auto a=r.get_header_value("Authorization");if(a.empty())a=r.get_header_value("X-MiniVR-Authorization");if(a.starts_with("Bearer "))return a.substr(7);return cookie(r,"MINIVR");}
static void reply(httplib::Response&r,const J&j,int status=200){r.status=status;r.set_header("Cache-Control","no-store");r.set_content(j.dump(-1,' ',false,J::error_handler_t::replace),"application/json; charset=utf-8");}
static I param(const httplib::Request&r,const char*k){auto s=r.get_param_value(k);check(std::regex_match(s,std::regex("[1-9][0-9]{0,17}")),"Invalid ID");return std::stoll(s);}

static std::string html(std::string s){std::string o;for(char c:s){switch(c){case '&':o+="&amp;";break;case '<':o+="&lt;";break;case '>':o+="&gt;";break;case '"':o+="&quot;";break;case '\'':o+="&#39;";break;default:o+=c;}}return o;}
static std::string safeJson(const J&j){auto s=j.dump(-1,' ',false,J::error_handler_t::replace);std::string o;for(char c:s){if(c=='<')o+="\\u003c";else if(c=='>')o+="\\u003e";else if(c=='&')o+="\\u0026";else o+=c;}return o;}
static std::string renderTemplate(const std::string&s,const std::map<std::string,std::string>&v){static const std::regex token("@@([A-Z]+)@@");std::string out;size_t pos=0;for(std::sregex_iterator it(s.begin(),s.end(),token),end;it!=end;++it){out+=s.substr(pos,it->position()-pos);auto f=v.find((*it)[1].str());if(f!=v.end())out+=f->second;pos=it->position()+it->length();}return out+s.substr(pos);}

class App{
 DB db;std::mutex mutex;J cfg;fs::path root,voiceDir,appDir,syncDataDir,syncConfig,syncLog;std::mutex syncMutex;std::thread syncThread;bool syncRunning=false;int syncExitCode=-1;
 J auth(const httplib::Request&r){auto t=credential(r);check(std::regex_match(t,std::regex("[a-f0-9]{64}")),"Сессия недоступна",401);auto u=db.one("SELECT u.id,u.display_name,u.role,s.csrf FROM native_sessions s JOIN users u ON u.id=s.user_id WHERE s.token_hash=? AND s.expires>? AND u.active=1 AND u.session_version=s.session_version",{hash(t),now()});check(!u.is_null(),"Сессия недоступна",401);return u;}
 void csrf(const httplib::Request&r,const J&u){check(u["role"]=="teacher"&&r.get_header_value("X-CSRF-Token")==str(u["csrf"]),"Доступ запрещён",403);}
 J groups(const J&u){return u["role"]=="teacher"?db.query("SELECT id,name FROM teaching_groups WHERE owner_id=? ORDER BY name",{u["id"]}):db.query("SELECT g.id,g.name FROM teaching_groups g JOIN teaching_members m ON m.group_id=g.id WHERE m.student_id=? ORDER BY g.name",{u["id"]});}
 void access(I group,const J&u){auto g=u["role"]=="teacher"?db.one("SELECT id FROM teaching_groups WHERE id=? AND owner_id=?",{group,u["id"]}):db.one("SELECT group_id FROM teaching_members WHERE group_id=? AND student_id=?",{group,u["id"]});check(!g.is_null(),"Группа недоступна",403);}
 J issue(const J&u,httplib::Response&r,bool bearer){auto t=randomToken(),c=randomToken();db.query("DELETE FROM native_sessions WHERE expires<=?",{now()});db.query("INSERT INTO native_sessions VALUES(?,?,?,?,?)",{hash(t),u["id"],u["session_version"],c,now()+86400000LL*30});J out={{"role",u["role"]},{"name",u["display_name"]},{"groups",groups(u)},{"csrf",c}};if(bearer)out["token"]=t;else r.set_header("Set-Cookie","MINIVR="+t+"; Path=/; HttpOnly; SameSite=Strict");return out;}
 J enroll(const httplib::Request&r,const J&in,httplib::Response&res){check(cfg.value("local_students",false)&&lan(r.remote_addr),"Локальный режим отключён",403);auto device=str(in.value("device",J()));check(std::regex_match(device,std::regex("[a-f0-9]{64}")));I g=cfg.value("group_id",0LL);DB::Tx tx(db);check(!db.one("SELECT id FROM teaching_groups WHERE id=?",{g}).is_null(),"Группа не настроена");auto name="lan-"+hash(device).substr(0,60);auto u=db.one("SELECT * FROM users WHERE username=?",{name});if(u.is_null()){auto rows=db.query("SELECT display_name FROM users WHERE username LIKE 'lan-%'");check(rows.size()<size_t(cfg.value("max_students",100)),"Лимит учащихся");I n=1;for(auto&a:rows){std::smatch m;auto s=str(a["display_name"]);if(std::regex_match(s,m,std::regex("Ученик-([0-9]{1,9})")))n=std::max(n,std::stoll(m[1])+1);}db.query("INSERT INTO users(username,display_name,password_hash,role) VALUES(?,?,?,'student')",{name,"Ученик-"+std::to_string(n),"!"});u=db.one("SELECT * FROM users WHERE username=?",{name});}check(u["active"]==1&&u["role"]=="student","Устройство заблокировано",403);db.query("INSERT OR IGNORE INTO teaching_members VALUES(?,?)",{g,u["id"]});db.query("DELETE FROM native_sessions WHERE user_id=?",{u["id"]});auto out=issue(u,res,true);res.set_header("Set-Cookie","MINIVR="+str(out["token"])+"; Path=/; HttpOnly; SameSite=Strict");out["groups"]=db.query("SELECT id,name FROM teaching_groups WHERE id=?",{g});out["local"]=true;tx.commit();return out;}
 std::string media(std::string p){if(p.empty())return p;auto origin=std::string("https://vr.specdpo.ru");if(p.starts_with(origin+"/"))p.erase(0,origin.size());if(p.find("://")!=std::string::npos||p.starts_with("//"))return "";if(!p.starts_with("/"))p="/"+p;return p;}
 void field(J&v,const char*k){if(v.contains(k)&&v[k].is_string())v[k]=media(str(v[k]));}
 void assetFields(J&v){if(v.is_object()){for(auto it=v.begin();it!=v.end();++it){if(it->is_string()){auto s=str(*it);if(s.starts_with("/uploads/")||s.starts_with("/tiles/")||s.starts_with("https://vr.specdpo.ru/uploads/")||s.starts_with("https://vr.specdpo.ru/tiles/"))*it=media(s);}else if(it->is_structured())assetFields(*it);}}else if(v.is_array())for(auto&x:v)assetFields(x);}
 void scene(J&v,I id){field(v,"image");field(v,"preview");field(v,"scene_audio");for(auto k:{"effects","guided_points","camera_keyframes"})if(v.contains(k)){v[k]=parse(str(v[k]),std::string(k)=="effects"?J::object():J::array());assetFields(v[k]);}v["tiles_manifest"]=nullptr;auto image=str(v["image"]);auto stem=fs::path(image.substr(0,image.find('?'))).stem().string();if(v["projection"]=="360"&&v["stereo"]=="mono"&&std::regex_match(stem,std::regex("[a-zA-Z0-9_.-]+"))&&fs::is_regular_file(root/"tiles"/stem/"manifest.json"))v["tiles_manifest"]="/tiles/"+stem+"/manifest.json";auto objects=db.query("SELECT id,name,file_url AS url,format,settings,sort_order FROM panorama_3d_objects WHERE panorama_id=? ORDER BY sort_order,id",{id});v["objects"]=J::array();for(auto&o:objects){o["settings"]=parse(str(o["settings"]),J::object());if(o["settings"].is_object()&&o["settings"].value("visible",true)==false)continue;field(o,"url");assetFields(o["settings"]);v["objects"].push_back(o);}}
 J catalog(const httplib::Request&r){auto a=r.get_param_value("action");if(a.empty()||a=="catalog"){auto p=db.query("SELECT id,title,description,image,preview,projection,stereo FROM panoramas WHERE published=1 ORDER BY id DESC");auto categories=db.query("SELECT c.id,c.title,c.description,c.cover,c.sort_order,(SELECT COUNT(*) FROM tours t WHERE t.category_id=c.id AND t.published=1) tour_count FROM tour_categories c WHERE c.published=1 AND EXISTS(SELECT 1 FROM tours t WHERE t.category_id=c.id AND t.published=1) ORDER BY c.sort_order,c.title,c.id");auto t=db.query("SELECT t.id,t.title,t.description,t.category_id,c.title category_title,COALESCE(NULLIF(t.cover,''),(SELECT p.preview FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=t.id AND p.published=1 ORDER BY s.sort_order,s.id LIMIT 1),'') cover,(SELECT COUNT(*) FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=t.id AND p.published=1) scene_count FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL) ORDER BY t.id DESC");for(auto&v:p){field(v,"preview");field(v,"image");}for(auto&v:categories)field(v,"cover");for(auto&v:t)field(v,"cover");return {{"version",1},{"categories",categories},{"panoramas",p},{"tours",t}};}if(a=="music"){auto t=db.query("SELECT id,title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id");for(auto&v:t)field(v,"file_path");return {{"version",1},{"tracks",t}};}I id=param(r,"id");if(a=="panorama"){auto p=db.one("SELECT id,title,description,image,preview,projection,stereo,effects FROM panoramas WHERE id=? AND published=1",{id});check(!p.is_null(),"not_found",404);scene(p,id);return {{"version",1},{"panorama",p}};}check(a=="tour");auto t=db.one("SELECT t.id,t.title,t.description,t.cover,t.start_scene_id,t.category_id,c.title category_title FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.id=? AND t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL)",{id});check(!t.is_null(),"not_found",404);field(t,"cover");auto s=db.query("SELECT s.id,s.panorama_id,COALESCE(NULLIF(s.title,''),p.title) title,p.description,s.duration_seconds,s.guided_points,s.scene_audio,s.camera_keyframes,s.geo_lat,s.geo_lng,s.start_yaw,s.start_pitch,s.start_fov,p.image,p.preview,p.projection,p.stereo,p.effects FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=? AND p.published=1 ORDER BY s.sort_order,s.id",{id});for(auto&v:s)scene(v,integer(v["panorama_id"]));auto h=db.query("SELECT h.*,target.panorama_id target_panorama_id FROM hotspots h JOIN tour_scenes s ON s.id=h.scene_id JOIN panoramas p ON p.id=s.panorama_id LEFT JOIN tour_scenes target ON target.id=h.target_scene_id WHERE s.tour_id=? AND p.published=1 ORDER BY h.id",{id});J filtered=J::array();for(auto&v:h){if(v["type"]=="scene"&&std::none_of(s.begin(),s.end(),[&](const J&x){return x["id"]==v["target_scene_id"];}))continue;if(v["type"]=="image"){field(v,"content");field(v,"depth_map");}filtered.push_back(v);}return {{"version",1},{"tour",t},{"scenes",s},{"hotspots",filtered}};}
 J state(I g,I time){auto row=db.one("SELECT state FROM group_lessons WHERE group_id=?",{g});if(row.is_null())return nullptr;J s=parse(str(row["state"]),nullptr);if(s.is_null())return s;
  if(!s.contains("test_mode")||!s.contains("has_final_quiz")){I tour=integer(s["tour"]);auto setting=db.one("SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?",{tour});if(!s.contains("test_mode"))s["test_mode"]=setting.is_null()?J("auto"):setting["launch_mode"];if(!s.contains("has_final_quiz"))s["has_final_quiz"]=integer(db.one("SELECT COUNT(*) n FROM edu_items WHERE tour_id=? AND scene_id=0 AND kind='quiz'",{tour})["n"])>0;}
  if(!s.contains("quiz_started"))s["quiz_started"]=false;
  if(!s.contains("pointer"))s["pointer"]=nullptr;
  if(s["pointer"].is_object()&&integer(s["pointer"].value("expires",J(0)))<=time)s["pointer"]=nullptr;
  if(s["status"]=="running")while(integer(s["deadline"])>0&&time>=integer(s["deadline"])){I i=integer(s["index"])+1;s["view"]=nullptr;s["pointer"]=nullptr;if(i>=I(s["scenes"].size())){s["status"]="finished";s["deadline"]=0;break;}s["index"]=i;I d=integer(s["scenes"][i]["duration"])*1000;s["deadline"]=d?integer(s["deadline"])+d:0;}
  return s;}
 I duration(const J&v){I n=integer(v);check(n>=0&&n<=3600);return n;}
 J command(I g,J s,const J&in,I time){auto a=str(in.value("action",J()));if(a=="assign"){I t=integer(in.at("tour"));auto scenes=db.query("SELECT s.id,s.panorama_id,COALESCE(s.title,p.title) title,COALESCE(s.duration_seconds,30) duration FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id JOIN tours t ON t.id=s.tour_id LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.id=? AND t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL) AND p.published=1 ORDER BY s.sort_order,s.id",{t});check(!scenes.empty(),"Экскурсия недоступна");for(auto&v:scenes)duration(v["duration"]);s={{"tour",t},{"scenes",scenes},{"index",0},{"status","ready"},{"deadline",0},{"remaining",0},{"audio",true},{"hide",false},{"cardboard",false},{"view",nullptr},{"pointer",nullptr},{"revision",0},{"lesson",randomToken(12)},{"quiz_started",false}};
   auto setting=db.one("SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?",{t});
   s["test_mode"]=setting.is_null()?J("auto"):setting["launch_mode"];
   s["has_final_quiz"]=integer(db.one("SELECT COUNT(*) n FROM edu_items WHERE tour_id=? AND scene_id=0 AND kind='quiz'",{t})["n"])>0;}else{check(!s.is_null()&&in.value("lesson",J())==s["lesson"],"Экскурсия изменилась");I i=integer(s["index"]);auto d=[&]{return duration(s["scenes"][integer(s["index"])]["duration"])*1000;};if(a=="start"){if(s["status"]=="finished"){s["index"]=0;s["quiz_started"]=false;}if(s["status"]!="running"){I n=s["status"]=="paused"?integer(s["remaining"]):d();s["deadline"]=n?time+n:0;s["status"]="running";}}else if(a=="pause"){if(s["status"]=="running"){s["remaining"]=std::max(0LL,integer(s["deadline"])-time);s["deadline"]=0;s["status"]="paused";}}else if(a=="stop"){s["status"]="ready";s["index"]=0;s["deadline"]=0;s["remaining"]=0;s["view"]=nullptr;s["quiz_started"]=false;}else if(a=="scene"){I n=integer(in.at("index"));check(n>=0&&n<I(s["scenes"].size()));s["index"]=n;s["view"]=nullptr;if(s["status"]=="finished")s["status"]="ready";s["remaining"]=d();s["deadline"]=s["status"]=="running"&&d()?time+d():0;}else if(a=="durations"){auto v=in.at("durations");check(v.is_array()&&v.size()==s["scenes"].size());I old=d();for(size_t k=0;k<v.size();k++)s["scenes"][k]["duration"]=duration(v[k]);if(old!=d()){s["remaining"]=d();s["deadline"]=s["status"]=="running"&&d()?time+d():0;}}else if(a=="audio"||a=="hide"||a=="cardboard"){check(in.at("value").is_boolean());s[a]=in["value"];}else if(a=="release"){s["view"]=nullptr;}
 else if(a=="quiz-start"){check(s.value("has_final_quiz",false)&&(s["status"]=="running"||s["status"]=="paused"||s["status"]=="finished")&&s.value("test_mode",std::string("auto"))=="manual","Итоговый тест недоступен");s["status"]="finished";s["deadline"]=0;s["remaining"]=0;s["view"]=nullptr;s["quiz_started"]=true;}
 else if(a=="pointer"){check(in.at("scene")==s["scenes"][i]["id"]);if(in.value("enabled",false)){s["pointer"]={{"scene",in["scene"]},{"yaw",std::fmod(num(in.at("yaw")),360.)},{"pitch",std::clamp(num(in.at("pitch")),-90.,90.)},{"expires",time+1800}};}else s["pointer"]=nullptr;}
 else if(a=="view"){check(in.at("scene")==s["scenes"][i]["id"]);s["view"]={{"yaw",std::fmod(num(in.at("yaw")),360.)},{"pitch",std::clamp(num(in.at("pitch")),-85.,85.)},{"fov",std::clamp(num(in.at("fov")),30.,95.)},{"stamp",randomToken(8)}};}else if(a=="ink"||a=="ink-undo"||a=="ink-clear"){check(in.at("scene")==s["scenes"][i]["id"]);auto key=std::to_string(integer(in["scene"]));if(!s.contains("ink")||!s["ink"].is_object())s["ink"]=J::object();auto& strokes=s["ink"][key];if(!strokes.is_array())strokes=J::array();if(a=="ink-clear")strokes=J::array();else if(a=="ink-undo"){if(!strokes.empty())strokes.erase(strokes.end()-1);}else{auto v=in.at("stroke");check(std::regex_match(str(v.at("color")),std::regex("#[a-fA-F0-9]{6}")));double w=num(v.at("width"));check(w>=.1&&w<=3);auto p=v.at("points");check(p.is_array()&&!p.empty()&&p.size()<=400&&strokes.size()<150);size_t total=p.size();for(auto&list:s["ink"])for(auto&stroke:list)total+=stroke["points"].size();check(total<=12000);for(auto&pt:p){check(pt.is_array()&&pt.size()==2);check(std::abs(num(pt[0]))<=360&&std::abs(num(pt[1]))<=90);}strokes.push_back(v);}}else throw Error(400,"Неизвестная команда");}s["revision"]=integer(s["revision"])+1;db.query("INSERT INTO group_lessons VALUES(?,?) ON CONFLICT(group_id) DO UPDATE SET state=excluded.state",{g,s.dump()});return s;}
 bool active(const J&s){return !s.is_null()&&(s["status"]=="running"||s["status"]=="paused");}
 J lesson(const httplib::Request&r){auto u=auth(r);I g=param(r,"group"),t=now();access(g,u);auto s=state(g,t);if(r.method=="POST"){csrf(r,u);check(u["role"]=="teacher","Доступ запрещён",403);DB::Tx tx(db);s=command(g,s,J::parse(r.body),t);tx.commit();}else if(u["role"]=="student")db.query("INSERT INTO classroom_presence VALUES(?,?,?) ON CONFLICT(group_id,student_id) DO UPDATE SET last_seen=excluded.last_seen WHERE last_seen<=excluded.last_seen-5000",{g,u["id"],t});J out={{"state",s},{"now",t},{"voice",active(s)?db.query("SELECT id,created FROM classroom_voice WHERE group_id=? AND lesson=? AND created>=? ORDER BY id",{g,s["lesson"],t-600000}):J::array()}};if(u["role"]=="teacher"){auto m=db.query("SELECT u.id,u.display_name,p.last_seen FROM teaching_members m JOIN users u ON u.id=m.student_id LEFT JOIN classroom_presence p ON p.group_id=m.group_id AND p.student_id=m.student_id WHERE m.group_id=? AND u.role='student' ORDER BY u.display_name",{g});for(auto&v:m)v["online"]=!v["last_seen"].is_null()&&t-integer(v["last_seen"])<=20000;out["members"]=m;}return out;}
 J education(const httplib::Request&r){
  auto u=auth(r);I tour=param(r,"tour"),g=r.has_param("group")?param(r,"group"):0,t=now();
  J s=nullptr;if(g){access(g,u);s=state(g,t);check(!s.is_null()&&integer(s["tour"])==tour,"Экскурсия изменилась",409);}
  auto action=r.get_param_value("action");if(action.empty())action="items";
  if(r.method=="POST")check(r.get_header_value("X-CSRF-Token")==str(u["csrf"]),"Неверный токен",403);
  if(action=="gaze"&&r.method=="POST"){
   check(g>0&&u["role"]=="student"&&active(s),"Только ученик активного занятия",403);
   auto in=J::parse(r.body);check(in.is_object()&&in.value("lesson",J())==s["lesson"]&&integer(in.value("scene",J(0)))==integer(s["scenes"][integer(s["index"])]["id"]),"Занятие изменилось",409);
   double yaw=num(in.at("yaw")),pitch=num(in.at("pitch"));check(yaw>=-180&&yaw<=180&&pitch>=-90&&pitch<=90,"Неверные координаты");
   db.query("INSERT INTO edu_gaze(group_id,student_id,lesson,scene_id,yaw,pitch,seen) VALUES(?,?,?,?,?,?,?) ON CONFLICT(group_id,student_id) DO UPDATE SET lesson=excluded.lesson,scene_id=excluded.scene_id,yaw=excluded.yaw,pitch=excluded.pitch,seen=excluded.seen",{g,u["id"],s["lesson"],in["scene"],yaw,pitch,t});
   return {{"ok",true}};
  }
  if(action=="gaze"&&r.method=="GET"){
   check(g>0&&u["role"]=="teacher","Только преподаватель",403);
   return {{"members",db.query("SELECT u.display_name,g.yaw,g.pitch FROM edu_gaze g JOIN teaching_members m ON m.group_id=g.group_id AND m.student_id=g.student_id JOIN users u ON u.id=g.student_id WHERE g.group_id=? AND g.lesson=? AND g.scene_id=? AND g.seen>=?",{g,s["lesson"],s["scenes"][integer(s["index"])]["id"],t-5000})}};
  }
  if(action=="items"&&r.method=="GET"){
   if(g)check((s["status"]=="running"||s["status"]=="paused")||(s["status"]=="finished"&&(s.value("test_mode",std::string("auto"))=="auto"||s.value("quiz_started",false))),"Тест пока недоступен",403);
   auto rows=db.query("SELECT id,scene_id,kind,body FROM edu_items WHERE tour_id=? ORDER BY id",{tour});J items=J::array();
   for(auto&v:rows){J b=parse(str(v["body"]),J::object());if(!b.is_object())continue;if(str(v["kind"])=="quiz")b.erase("answer");J item={{"id",v["id"]},{"scene_id",v["scene_id"]},{"kind",v["kind"]}};item.update(b);items.push_back(std::move(item));}
   return {{"items",items},{"csrf",u["csrf"]},{"student",u["role"]=="student"},{"lesson",s.is_null()?std::string():str(s["lesson"])}};
  }
  if(action=="report"&&r.method=="GET"){
   check(g>0&&u["role"]=="teacher","Только преподаватель",403);
   check(!s.is_null()&&integer(s["tour"])==tour,"Занятие не найдено",404);
   auto rows=db.query(
    "SELECT u.id student_id,u.display_name,"
    "COUNT(DISTINCT e.id) total,"
    "COUNT(DISTINCT a.item_id) answered,"
    "COALESCE(SUM(CASE WHEN a.correct=1 THEN 1 ELSE 0 END),0) correct,"
    "COALESCE(SUM(a.points),0) points "
    "FROM teaching_members m JOIN users u ON u.id=m.student_id "
    "LEFT JOIN edu_items e ON e.tour_id=? AND e.scene_id=0 AND e.kind='quiz' "
    "LEFT JOIN (SELECT item_id,student_id,group_id,tour_id,lesson,MAX(correct) correct,MAX(points) points "
    "FROM edu_attempts WHERE group_id=? AND tour_id=? AND lesson=? "
    "GROUP BY item_id,student_id,group_id,tour_id,lesson) a "
    "ON a.item_id=e.id AND a.student_id=u.id AND a.group_id=m.group_id "
    "WHERE m.group_id=? AND u.role='student' "
    "GROUP BY u.id,u.display_name ORDER BY u.display_name",
    {tour,g,tour,str(s["lesson"]),g});
   return {{"lesson",s["lesson"]},{"tour",tour},{"status",s["status"]},{"rows",rows}};
  }
  if(action=="answer"&&r.method=="POST"){
   check(g>0&&u["role"]=="student","Только ученик может отвечать",403);
   auto in=J::parse(r.body);check(in.is_object()&&in.value("lesson",J())==s["lesson"],"Занятие изменилось",409);
   I item=integer(in.at("item"));auto row=db.one("SELECT id,scene_id,kind,body FROM edu_items WHERE id=? AND tour_id=?",{item,tour});check(!row.is_null(),"Задание не найдено",404);
   I scene=integer(row["scene_id"]);std::string kind=str(row["kind"]);J b=parse(str(row["body"]),J::object());bool final=scene==0;
   if(final)check(s["status"]=="finished"&&(s.value("test_mode",std::string("auto"))=="auto"||s.value("quiz_started",false))&&kind=="quiz","Итоговый тест не запущен",403);
   else check(active(s)&&scene==integer(s["scenes"][integer(s["index"])]["id"]),"Задание не относится к текущей панораме",409);
   bool correct=false;
   if(kind=="quiz"){I answer=integer(in.at("answer"));check(b.contains("options")&&answer>=0&&answer<I(b["options"].size()),"Неверный ответ");correct=answer==integer(b["answer"]);}
   else if(kind=="find"){
    double yaw=num(in.at("yaw")),pitch=num(in.at("pitch"));check(yaw>=-180&&yaw<=180&&pitch>=-90&&pitch<=90,"Неверные координаты");
    if(b.contains("polygon")&&b["polygon"].is_array()&&b["polygon"].size()>=3){
     auto wrap=[](double x){return std::fmod(std::fmod(x+180.,360.)+360.,360.)-180.;};
     std::vector<std::pair<double,double>> pts;double prev=num(b["polygon"][0][0]);for(auto&p:b["polygon"]){double x=prev+wrap(num(p[0])-prev);pts.emplace_back(x,num(p[1]));prev=x;}
     double center=0;for(auto&p:pts)center+=p.first;center/=pts.size();double x=center+wrap(yaw-center);bool inside=false;
     for(size_t a=0,z=pts.size()-1;a<pts.size();z=a++){auto [ax,ay]=pts[z];auto [bx,by]=pts[a];if((ay>pitch)!=(by>pitch)&&x<(bx-ax)*(pitch-ay)/(by-ay)+ax)inside=!inside;}correct=inside;
    }else{
     constexpr double rad=3.14159265358979323846/180.;double y=yaw*rad,p=pitch*rad,ty=num(b.at("yaw"))*rad,tp=num(b.at("pitch"))*rad;
     double dot=std::sin(tp)*std::sin(p)+std::cos(tp)*std::cos(p)*std::cos(y-ty);double distance=std::acos(std::clamp(dot,-1.,1.))/rad;correct=distance<=num(b.value("radius",J(8)));
    }
   }else throw Error(400,"Это задание не требует ответа");
   I points=correct?integer(b.value("points",J(1))):0;
   db.query("INSERT INTO edu_attempts(item_id,student_id,group_id,tour_id,lesson,correct,points,created_at) VALUES(?,?,?,?,?,?,?,?)",{item,u["id"],g,tour,s["lesson"],correct?1:0,points,t});
   return {{"correct",correct},{"points",points}};
  }
  throw Error(405,"Неизвестная операция");
 }
 void voice(const httplib::Request&r,httplib::Response&res){auto u=auth(r);I g=param(r,"group"),t=now();access(g,u);auto s=state(g,t);check(active(s),"Нет активной экскурсии",404);if(r.method=="POST"){csrf(r,u);check(r.get_param_value("lesson")==str(s["lesson"]));auto&b=r.body;check(b.size()>=12&&b.size()<=1048576);std::string mime;if(b.starts_with("OggS"))mime="audio/ogg";else if(b.substr(4,4)=="ftyp")mime="audio/mp4";else if(b.substr(0,4)==std::string("\x1a\x45\xdf\xa3",4))mime="audio/webm";else throw Error(400,"Неверный формат");auto recent=db.one("SELECT COUNT(*) n,MAX(created) last FROM classroom_voice WHERE group_id=? AND created>=?",{g,t-600000});check(integer(recent["n"])<60&&(recent["last"].is_null()||t-integer(recent["last"])>=1500),"Слишком частая отправка",429);for(auto&old:db.query("SELECT token FROM classroom_voice WHERE created<? LIMIT 100",{t-600000})){auto token=str(old["token"]);if(std::regex_match(token,std::regex("[a-f0-9]{48}")))fs::remove(voiceDir/token);}db.query("DELETE FROM classroom_voice WHERE created<?",{t-600000});auto token=randomToken(24);std::ofstream f(voiceDir/token,std::ios::binary);f.write(b.data(),b.size());f.close();check(bool(f),"Ошибка записи",500);try{db.query("INSERT INTO classroom_voice(group_id,lesson,token,mime,created) VALUES(?,?,?,?,?)",{g,s["lesson"],token,mime,t});}catch(...){fs::remove(voiceDir/token);throw;}reply(res,{{"id",sqlite3_last_insert_rowid(db.p)}});}else{auto v=db.one("SELECT token,mime FROM classroom_voice WHERE id=? AND group_id=? AND lesson=? AND created>=?",{param(r,"id"),g,s["lesson"],t-600000});check(!v.is_null(),"not_found",404);auto token=str(v["token"]);check(std::regex_match(token,std::regex("[a-f0-9]{48}")),"not_found",404);res.set_header("Cache-Control","no-store");res.set_content(read(voiceDir/token),str(v["mime"]).c_str());}}
 J musicTracks(){auto t=db.query("SELECT id,title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id");for(auto&v:t)field(v,"file_path");return t;}
 fs::path syncScript()const{
  std::vector<fs::path> candidates={appDir/"scripts"/"sync_site_apply_windows.py",appDir.parent_path()/"scripts"/"sync_site_apply_windows.py",appDir.parent_path().parent_path()/"server-native"/"scripts"/"sync_site_apply_windows.py"};
  for(const auto&p:candidates)if(fs::is_regular_file(p))return fs::canonical(p);
  return {};
 }
 static std::string quoteCommandPath(const fs::path&p){return "\""+fs::absolute(p).string()+"\"";}
 void siteSync(const httplib::Request&r,httplib::Response&res){
  auto u=auth(r);check(u["role"]=="teacher","Только преподаватель может запускать синхронизацию",403);
  auto action=r.get_param_value("action");
  if(r.method=="GET"&&action=="status"){
   std::lock_guard guard(syncMutex);std::string logText;
   if(fs::is_regular_file(syncLog)){std::ifstream f(syncLog,std::ios::binary);if(f){f.seekg(0,std::ios::end);auto n=static_cast<std::streamoff>(f.tellg());if(n>65536)f.seekg(n-std::streamoff(65536),std::ios::beg);else f.seekg(0);logText.assign(std::istreambuf_iterator<char>(f),{});}}
   std::string savedSite="https://vr.specdpo.ru";if(fs::is_regular_file(syncConfig)){auto saved=parse(read(syncConfig),J::object());savedSite=str(saved.value("site",J(savedSite)));}reply(res,{{"configured",fs::is_regular_file(syncConfig)},{"site",savedSite},{"running",syncRunning},{"exit_code",syncExitCode<0?J(nullptr):J(syncExitCode)},{"log",logText}});return;
  }
  check(r.method=="POST"&&action=="start","Method not allowed",405);csrf(r,u);
  J in=parse(r.body,J::object());check(in.is_object(),"Invalid request");
  std::string site=in.value("site",std::string("https://vr.specdpo.ru"));while(!site.empty()&&site.back()=='/')site.pop_back();
  std::string token=in.value("token",std::string());
  if(token.empty()&&fs::is_regular_file(syncConfig)){auto saved=parse(read(syncConfig),J::object());token=str(saved.value("token",J()));}
  check(std::regex_match(site,std::regex("https://[A-Za-z0-9.-]+(:[0-9]{1,5})?")),"Укажите HTTPS-адрес сайта без пути");
  check(std::regex_match(token,std::regex("[a-f0-9]{64}")),"Введите токен синхронизации с сайта");
  auto script=syncScript();check(!script.empty(),"Не найден scripts/sync_site_apply_windows.py. Обновите папку server-native/scripts.",500);
  fs::create_directories(syncDataDir);
  auto configTmp=syncConfig;configTmp+=".tmp";
  {std::ofstream f(configTmp,std::ios::binary|std::ios::trunc);check(bool(f),"Не удалось сохранить настройки синхронизации",500);f<<J{{"site",site},{"token",token},{"database",cfg.value("database",std::string("data/minivr.sqlite"))},{"media_root",cfg.value("media_root",std::string("public"))}}.dump(2);f.close();check(bool(f),"Не удалось сохранить настройки синхронизации",500);}
  std::error_code ec;fs::rename(configTmp,syncConfig,ec);if(ec){fs::remove(syncConfig,ec);ec.clear();fs::rename(configTmp,syncConfig,ec);}check(!ec,"Не удалось заменить настройки синхронизации",500);std::error_code permError;fs::permissions(syncConfig,fs::perms::owner_read|fs::perms::owner_write,fs::perm_options::replace,permError);
  auto schema=fs::path(cfg.value("schema",std::string("schema.sql")));if(schema.is_relative())schema=appDir/schema;
  std::string command;
#ifdef _WIN32
  command=(std::system("where py >nul 2>nul")==0?"py -3 ":"python ");
#else
  command="python3 ";
#endif
  command+=quoteCommandPath(script)+" --config "+quoteCommandPath(syncConfig)+" --root "+quoteCommandPath(appDir)+" --schema "+quoteCommandPath(schema)+" --delay 20 > "+quoteCommandPath(syncLog)+" 2>&1";
  {
   std::lock_guard guard(syncMutex);check(!syncRunning,"Синхронизация уже выполняется",409);
   if(syncThread.joinable())syncThread.join();
   syncExitCode=-1;syncRunning=true;
   syncThread=std::thread([this,command](){int code=std::system(command.c_str());std::lock_guard done(syncMutex);syncExitCode=code;syncRunning=false;std::ofstream f(syncLog,std::ios::binary|std::ios::app);if(f)f<<"\n[SYNC_EXIT_CODE] "<<code<<"\n";});
  }
  reply(res,{{"ok",true},{"running",true},{"site",site}});
 }
 void page(const httplib::Request&r,httplib::Response&res){
  try{std::lock_guard l(mutex);check(lan(r.remote_addr),"LAN only",403);
   auto index=fs::path(cfg.value("web_index",std::string("web/index.html")));auto dir=index.parent_path();
   std::map<std::string,std::string> v{{"TRACKS",safeJson(musicTracks())}};std::string file="index.html";
   if(r.path=="/classroom"||r.path=="/classroom.php"||r.path=="/login"||r.path=="/login.php")file="classroom.html";else if(r.path=="/student"||r.path=="/student.php")file="student.html";
   else if(r.path=="/tour"||r.path=="/tour.php"||r.path=="/viewer"||r.path=="/viewer.php"){
    bool isTour=r.path.starts_with("/tour");I id=param(r,"id");I tid=isTour?id:(r.has_param("tour")?param(r,"tour"):0);J data,p,hot=J::array(),scenes=J::array();I sid=0,idx=-1;
    if(tid){httplib::Request q;q.params.emplace("action","tour");q.params.emplace("id",std::to_string(tid));data=catalog(q);scenes=data["scenes"];check(!scenes.empty(),"Экскурсия пуста",404);}
    if(isTour){file="tour.html";auto t=data["tour"];auto first=scenes[0];for(auto&s:scenes)if(s["id"]==t["start_scene_id"])first=s;v["TITLE"]=html(str(t["title"]));auto categoryTitle=str(t["category_title"]);v["CATEGORY"]=html(categoryTitle.empty()?"ВИРТУАЛЬНАЯ ЭКСКУРСИЯ":categoryTitle);v["DESCRIPTION"]=html(str(t["description"]));v["START"]="/viewer.php?id="+first["panorama_id"].dump()+"&amp;tour="+std::to_string(tid)+"&amp;scene="+first["id"].dump();v["TOURJSON"]=safeJson(data);}
    else{file="viewer.html";if(tid){sid=param(r,"scene");for(size_t i=0;i<scenes.size();i++)if(scenes[i]["id"]==sid&&scenes[i]["panorama_id"]==id){p=scenes[i];idx=I(i);break;}check(idx>=0,"Панорама недоступна",404);for(auto&h:data["hotspots"])if(h["scene_id"]==sid)hot.push_back(h);}
     else{httplib::Request q;q.params.emplace("action","panorama");q.params.emplace("id",std::to_string(id));p=catalog(q)["panorama"];}
     J objects=J::array();for(auto&o:p["objects"]){J s=o["settings"].is_object()?o["settings"]:J::object();for(auto k:{"id","name","url","format"})s[k]=o[k];objects.push_back(s);}
     for(auto& s:scenes){if(s["effects"].is_object())s["effects"]=s["effects"].dump();}
     for(auto k:{"title","image","projection","stereo"}){std::string upper=k;for(auto&c:upper)c=char(std::toupper(static_cast<unsigned char>(c)));v[upper]=html(str(p[k]));}
     v["CLASSROOM"]=r.has_param("classroom")&&r.get_param_value("classroom")!="0"?"1":"0";v["BACK"]=tid?"/tour.php?id="+std::to_string(tid):"/";v["TOUR"]=std::to_string(tid);v["SCENE"]=std::to_string(sid);v["TILES"]=html(str(p["tiles_manifest"]));v["EFFECTS"]=html(p["effects"].dump());v["OBJECTS"]=html(objects.dump());v["MUSIC"]=p["effects"].is_object()&&p["effects"].contains("musicTrackId")&&p["effects"]["musicTrackId"].is_number_integer()?p["effects"]["musicTrackId"].dump():"0";v["TOURDATA"]=safeJson(J{{"scenes",scenes},{"current",idx},{"title",p["title"]},{"description",p["description"]}});v["HOTSPOTS"]=safeJson(hot);
    }
   }
   res.set_header("Cache-Control","no-store");res.set_content(renderTemplate(read(file=="index.html"?index:dir/file),v),"text/html; charset=utf-8");
  }catch(const Error&e){res.status=e.status;res.set_content(e.what(),"text/plain; charset=utf-8");}catch(const std::exception&e){std::cerr<<e.what()<<'\n';res.status=500;res.set_content("Ошибка сервера","text/plain; charset=utf-8");}
 }

public:
 explicit App(J conf):db(conf.at("database").get<std::string>()),cfg(std::move(conf)),root(fs::canonical(cfg.at("media_root").get<std::string>())),voiceDir(cfg.value("voice_dir",std::string("data/voice"))),appDir(cfg.value("_app_dir",fs::current_path().string())){auto dbPath=fs::path(cfg.at("database").get<std::string>());if(dbPath.is_relative())dbPath=appDir/dbPath;syncDataDir=dbPath.parent_path();syncConfig=syncDataDir/"site-sync.json";syncLog=syncDataDir/"site-sync.log";db.exec(read(cfg.value("schema",std::string("schema.sql"))));auto columns=db.query("PRAGMA table_info(tours)");bool hasCategory=false;for(const auto&column:columns)if(str(column.value("name",J()))=="category_id")hasCategory=true;if(!hasCategory)db.exec("ALTER TABLE tours ADD COLUMN category_id INTEGER DEFAULT NULL");db.exec("CREATE INDEX IF NOT EXISTS native_tour_category ON tours(category_id,published)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_items(id INTEGER PRIMARY KEY AUTOINCREMENT,tour_id INTEGER NOT NULL,scene_id INTEGER NOT NULL,kind TEXT NOT NULL,body TEXT NOT NULL)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_attempts(id INTEGER PRIMARY KEY AUTOINCREMENT,item_id INTEGER NOT NULL,student_id INTEGER NOT NULL,group_id INTEGER NOT NULL,tour_id INTEGER NOT NULL,lesson TEXT NOT NULL,correct INTEGER NOT NULL,points INTEGER NOT NULL,created_at INTEGER NOT NULL)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_gaze(group_id INTEGER NOT NULL,student_id INTEGER NOT NULL,lesson TEXT NOT NULL,scene_id INTEGER NOT NULL,yaw REAL NOT NULL,pitch REAL NOT NULL,seen INTEGER NOT NULL,PRIMARY KEY(group_id,student_id))");
  db.exec("CREATE TABLE IF NOT EXISTS edu_tour_settings(tour_id INTEGER PRIMARY KEY,launch_mode TEXT NOT NULL DEFAULT 'auto')");
  fs::create_directories(voiceDir);}
 bool hasTeacher(){return !db.one("SELECT id FROM users WHERE role='teacher' LIMIT 1").is_null();}
 void bootstrapTeacher(const std::string&username,const std::string&displayName,const std::string&passwordHash,const std::string&groupName){
  check(std::regex_match(username,std::regex("[A-Za-z0-9_.-]{3,64}")),"Некорректный логин преподавателя");
  check(!displayName.empty()&&displayName.size()<=400,"Укажите ФИО преподавателя");
  check(!groupName.empty()&&groupName.size()<=200,"Некорректное название группы");
  check(std::regex_match(passwordHash,std::regex("pbkdf2_sha256\\$[0-9]{6,7}\\$[a-f0-9]{32}\\$[a-f0-9]{64}")),"Некорректный хеш пароля");
  DB::Tx tx(db);
  if(hasTeacher()){tx.commit();std::cout<<"Преподаватель уже существует; существующие учётные записи сохранены.\n";return;}
  check(db.one("SELECT id FROM users WHERE username=? COLLATE NOCASE",{username}).is_null(),"Такой логин уже существует");
  I groupId=cfg.value("group_id",1LL);if(groupId<1)groupId=1;
  check(db.one("SELECT id FROM teaching_groups WHERE id=?",{groupId}).is_null(),"Группа с ID из group_id уже существует. Измените group_id в config.json и повторите.");
  db.query("INSERT INTO users(username,display_name,password_hash,role,active) VALUES(?,?,?,'teacher',1)",{username,displayName,passwordHash});
  I teacherId=integer(db.one("SELECT id FROM users WHERE username=? COLLATE NOCASE",{username})["id"]);
  db.query("INSERT INTO teaching_groups(id,owner_id,name) VALUES(?,?,?)",{groupId,teacherId,groupName});
  tx.commit();std::cout<<"Создан преподаватель "<<username<<" и группа "<<groupName<<" (ID "<<groupId<<").\n";
 }
 ~App(){if(syncThread.joinable())syncThread.join();}
 std::string liveSnapshot(std::string ip,std::string target,std::string cookieHeader){
  std::lock_guard l(mutex);check(lan(ip),"LAN only",403);
  std::smatch m;check(std::regex_match(target,m,std::regex("/ws\\?group=([1-9][0-9]{0,17})")));
  httplib::Request r;r.method="GET";r.remote_addr=ip;r.params.emplace("group",m[1].str());r.headers.emplace("Cookie",cookieHeader);
  return lesson(r).dump(-1,' ',false,J::error_handler_t::replace);
 }
 void setup(httplib::Server&server){
  for(auto path:{"/","/index.php","/classroom","/classroom.php","/login","/login.php","/student","/student.php","/tour","/tour.php","/viewer","/viewer.php"})server.Get(path,[this](const auto&r,auto&res){page(r,res);});
  auto webDir=fs::path(cfg.value("web_index",std::string("web/index.html"))).parent_path();
  for(auto folder:{"assets","native"})if(fs::is_directory(webDir/folder))server.set_mount_point(std::string("/")+folder,(webDir/folder).string());
  server.Get("/api/server-info",[this](const httplib::Request&r,httplib::Response&res){if(!lan(r.remote_addr)){res.status=403;return;}reply(res,{{"ws_port",cfg.value("ws_port",8081)}});});
  auto handler=[this](const httplib::Request&r,httplib::Response&res){try{std::lock_guard l(mutex);check(lan(r.remote_addr),"LAN only",403);if(r.path=="/api/site-sync.php"){siteSync(r,res);return;}else if(r.path=="/api/mobile.php"){check(r.method=="GET","Method not allowed",405);reply(res,catalog(r));}else if(r.path=="/api/group-lesson.php"){reply(res,lesson(r));}else if(r.path=="/api/classroom-voice.php"){voice(r,res);}else if(r.path=="/api/education.php"){reply(res,education(r));}else{auto a=r.get_param_value("action");bool student=r.path=="/api/student.php";if(a=="local"&&student&&r.method=="POST"){reply(res,enroll(r,J::parse(r.body),res));return;}if(a=="login"&&r.method=="POST"){auto in=J::parse(r.body);auto u=db.one("SELECT * FROM users WHERE username=?",{str(in.at("username"))});auto pw=str(in.at("password"));check(!pw.empty()&&pw.size()<=1024&&!u.is_null()&&u["active"]==1&&u["role"]==(student?J("student"):in.at("role")),"Неверный логин или пароль",401);auto h=str(u["password_hash"]);check(verifyPassword(pw,h),"Неверный логин или пароль",401);
      reply(res,issue(u,res,student));return;}auto u=auth(r);if(a=="logout"&&r.method=="POST"){if(!student)csrf(r,u);db.query("DELETE FROM native_sessions WHERE token_hash=?",{hash(credential(r))});res.set_header("Set-Cookie","MINIVR=; Max-Age=0; Path=/; HttpOnly; SameSite=Strict");reply(res,{{"ok",true}});}else if(r.method=="GET"&&(a.empty()||a=="groups"||a=="session"))reply(res,{{"name",u["display_name"]},{"role",u["role"]},{"groups",groups(u)},{"csrf",u["csrf"]}});else throw Error(405,"Method not allowed");}}catch(const Error&e){reply(res,{{"error",e.what()},{"code",e.status==401?"session_invalid":"request_failed"}},e.status);}catch(const J::exception&){reply(res,{{"error","Invalid JSON or parameters"}},400);}catch(const std::exception&e){std::cerr<<e.what()<<'\n';reply(res,{{"error","Server error"}},500);}};
  for(auto path:{"/api/mobile.php","/api/student.php","/api/desktop-session.php","/api/group-lesson.php","/api/classroom-voice.php","/api/education.php","/api/site-sync.php"}){server.Get(path,handler);server.Post(path,handler);}
  // Serve media explicitly instead of relying on cpp-httplib mount points.
  // This is reliable with Windows drive paths and nested tile directories.
  server.Get(R"(/(uploads|tiles)/(.+))",[this](const httplib::Request&r,httplib::Response&res){
   std::cerr<<"[MEDIA] request "<<r.path<<std::endl;
   try{
    const auto folder=r.matches[1].str();
    const auto relative=fs::path(r.matches[2].str());
    check(!relative.empty()&&!relative.is_absolute(), "Invalid media path",400);
    for(const auto&part:relative)check(part!=".."&&part!=".", "Invalid media path",400);
    const auto base=fs::canonical(root/folder);
    const auto candidate=(base/relative).lexically_normal();
    const auto relLex=fs::relative(candidate,base);
    check(!relLex.empty()&&!relLex.is_absolute()&&*relLex.begin()!="..","Invalid media path",403);
    // Missing media is a normal 404; canonical() throws for nonexistent paths.
    if(!fs::exists(candidate)||!fs::is_regular_file(candidate)){
      std::cerr<<"[MEDIA] missing file: "<<candidate.string()<<std::endl;
      res.status=404;
      res.set_content("Media file not found","text/plain; charset=utf-8");
      return;
    }
    const auto file=fs::canonical(candidate);
    std::cerr<<"[MEDIA] resolved "<<file.string()<<std::endl;
    const auto rel=fs::relative(file,base);
    check(!rel.empty()&&!rel.is_absolute()&&*rel.begin()!="..","Invalid media path",403);
    auto ext=file.extension().string();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
    std::string mime="application/octet-stream";
    if(ext==".webp")mime="image/webp";else if(ext==".jpg"||ext==".jpeg")mime="image/jpeg";else if(ext==".png")mime="image/png";else if(ext==".glb")mime="model/gltf-binary";else if(ext==".gltf")mime="model/gltf+json";else if(ext==".mp3")mime="audio/mpeg";else if(ext==".m4a")mime="audio/mp4";else if(ext==".ogg")mime="audio/ogg";else if(ext==".wav")mime="audio/wav";else if(ext==".mp4")mime="video/mp4";
    res.set_header("Cache-Control","public, max-age=3600");
    res.set_header("X-Content-Type-Options","nosniff");
    res.set_content(read(file),mime.c_str());
   }catch(const Error&e){res.status=e.status;res.set_content(e.what(),"text/plain; charset=utf-8");}
    catch(const std::exception&e){std::cerr<<e.what()<<'\n';res.status=404;res.set_content("Media file not found","text/plain; charset=utf-8");}
  });
  server.set_file_extension_and_mimetype_mapping("webp","image/webp");server.set_file_extension_and_mimetype_mapping("glb","model/gltf-binary");server.set_file_extension_and_mimetype_mapping("gltf","model/gltf+json");server.set_file_extension_and_mimetype_mapping("m4a","audio/mp4");
  server.Get("/health",[](const auto&,auto&r){reply(r,{{"ok",true},{"server","minivr-native"}});});
 }
};
int main(int argc,char**argv){try{
 const bool bootstrap=argc==7&&std::string(argv[1])=="--bootstrap-teacher";
 const bool checkTeacher=argc==3&&std::string(argv[1])=="--has-teacher";
 if(!bootstrap&&!checkTeacher&&argc!=2){std::cerr<<"Usage: minivr-server config.json | --has-teacher config.json | --bootstrap-teacher config.json username display_name password_hash group_name\\n";return 2;}
 const fs::path configFile=fs::absolute(fs::path(argv[bootstrap?2:checkTeacher?2:1])).lexically_normal();
 const fs::path base=configFile.parent_path();
 auto cfg=J::parse(read(configFile));
 check(cfg.is_object(),"Configuration must be a JSON object");
 const std::pair<const char*,const char*> defaults[]={{"database","data/minivr.sqlite"},{"schema","schema.sql"},{"media_root","public"},{"voice_dir","data/voice"},{"web_index","web/index.html"}};
 for(const auto&entry:defaults)if(!cfg.contains(entry.first)||!cfg[entry.first].is_string()||str(cfg[entry.first]).empty())cfg[entry.first]=entry.second;
 for(const auto&entry:defaults){fs::path p=cfg.at(entry.first).get<std::string>();if(p.is_relative())p=base/p;cfg[entry.first]=fs::absolute(p).lexically_normal().string();}
 cfg["_app_dir"]=base.string();
 fs::create_directories(fs::path(cfg.at("database").get<std::string>()).parent_path());
 const fs::path mediaRoot=cfg.at("media_root").get<std::string>();
 fs::create_directories(mediaRoot/"uploads");fs::create_directories(mediaRoot/"tiles");
 fs::create_directories(cfg.at("voice_dir").get<std::string>());
 App app(cfg);
 if(checkTeacher){std::cout<<(app.hasTeacher()?"yes":"no")<<"\\n";return 0;}
 if(bootstrap){app.bootstrapTeacher(argv[3],argv[4],argv[5],argv[6]);return 0;}
 httplib::Server server;
 server.new_task_queue=[n=std::clamp(cfg.value("threads",8),2,32)]{return new httplib::ThreadPool(n);};
 server.set_payload_max_length(1048576);server.set_read_timeout(10,0);server.set_write_timeout(30,0);app.setup(server);
 int wsPort=cfg.value("ws_port",8081);std::unique_ptr<live::Server> liveServer;
 if(wsPort>0&&wsPort<=65535)liveServer=std::make_unique<live::Server>(cfg.value("bind",std::string("127.0.0.1")),wsPort,[&app](auto ip,auto target,auto cookie){return app.liveSnapshot(ip,target,cookie);});
 std::cerr<<"[START] config="<<configFile.string()<<std::endl;
 std::cerr<<"[START] data_root="<<base.string()<<std::endl;
 std::cerr<<"[START] media_root="<<fs::canonical(mediaRoot).string()<<std::endl;
 for(const auto&name:{"uploads","tiles"}){auto p=mediaRoot/name;std::cerr<<"[START] "<<name<<" exists="<<fs::is_directory(p)<<" path="<<fs::absolute(p).string()<<std::endl;}
 std::cout<<"MiniVR native server listening\n";
 const auto bindAddress=cfg.value("bind",std::string("127.0.0.1"));
 return server.listen(bindAddress.c_str(),cfg.value("port",8080))?0:1;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
),b=encoded.find('
struct Error:std::runtime_error{int status;Error(int s,std::string m):runtime_error(std::move(m)),status(s){}};
static void check(bool ok,std::string msg="Invalid request",int status=400){if(!ok)throw Error(status,msg);}
static J parse(const std::string&s,J fallback){auto j=J::parse(s,nullptr,false);return j.is_discarded()?fallback:j;}
static std::string str(const J&j){return j.is_string()?j.get<std::string>():"";}
static I integer(const J&j){check(j.is_number_integer(),"Integer expected");return j.get<I>();}
static double num(const J&j){check(j.is_number(),"Number expected");double v=j.get<double>();check(std::isfinite(v));return v;}
static std::string read(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("Cannot read "+p.string());return {std::istreambuf_iterator<char>(f),{}};}
struct DB{
 sqlite3* p=nullptr;
 explicit DB(const std::string&name){if(sqlite3_open_v2(name.c_str(),&p,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_FULLMUTEX,nullptr)!=SQLITE_OK)throw std::runtime_error("Cannot open SQLite");sqlite3_busy_timeout(p,5000);exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;");}
 ~DB(){sqlite3_close(p);}
 void exec(const std::string&s){char*err=nullptr;if(sqlite3_exec(p,s.c_str(),nullptr,nullptr,&err)!=SQLITE_OK){std::string m=err?err:"SQLite error";sqlite3_free(err);throw std::runtime_error(m);}}
 J query(const std::string&s,J args=J::array()){
  sqlite3_stmt* raw=nullptr;if(sqlite3_prepare_v2(p,s.c_str(),-1,&raw,nullptr)!=SQLITE_OK)throw std::runtime_error(sqlite3_errmsg(p));
  std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> q(raw,sqlite3_finalize);
  int i=0;for(const auto&a:args){++i;int rc;if(a.is_null())rc=sqlite3_bind_null(raw,i);else if(a.is_number_integer())rc=sqlite3_bind_int64(raw,i,a.get<I>());else if(a.is_number())rc=sqlite3_bind_double(raw,i,a.get<double>());else{auto v=a.is_string()?str(a):a.dump();rc=sqlite3_bind_text(raw,i,v.c_str(),int(v.size()),SQLITE_TRANSIENT);}if(rc!=SQLITE_OK)throw std::runtime_error("SQLite bind");}
  J out=J::array();int rc;while((rc=sqlite3_step(raw))==SQLITE_ROW){J row=J::object();for(int c=0;c<sqlite3_column_count(raw);c++){std::string k=sqlite3_column_name(raw,c);switch(sqlite3_column_type(raw,c)){case SQLITE_INTEGER:row[k]=sqlite3_column_int64(raw,c);break;case SQLITE_FLOAT:row[k]=sqlite3_column_double(raw,c);break;case SQLITE_NULL:row[k]=nullptr;break;default:row[k]=reinterpret_cast<const char*>(sqlite3_column_text(raw,c));}}out.push_back(row);}if(rc!=SQLITE_DONE)throw std::runtime_error(sqlite3_errmsg(p));return out;
 }
 J one(const std::string&s,J a=J::array()){auto r=query(s,a);return r.empty()?J(nullptr):r[0];}
 struct Tx{DB&d;bool done=false;explicit Tx(DB&x):d(x){d.exec("BEGIN IMMEDIATE");}void commit(){d.exec("COMMIT");done=true;}~Tx(){if(!done)try{d.exec("ROLLBACK");}catch(...){}}};
};
static bool lan(const std::string&ip){int a,b,c,d;char extra;if(sscanf(ip.c_str(),"%d.%d.%d.%d%c",&a,&b,&c,&d,&extra)!=4)return ip=="::1";return a==10||a==127||(a==192&&b==168)||(a==172&&b>=16&&b<=31);}
static std::string cookie(const httplib::Request&r,const std::string&name){auto s=r.get_header_value("Cookie");std::regex re("(?:^|; *)"+name+"=([a-f0-9]{64})(?:;|$)");std::smatch m;return std::regex_search(s,m,re)?m[1].str():"";}
static std::string credential(const httplib::Request&r){auto a=r.get_header_value("Authorization");if(a.empty())a=r.get_header_value("X-MiniVR-Authorization");if(a.starts_with("Bearer "))return a.substr(7);return cookie(r,"MINIVR");}
static void reply(httplib::Response&r,const J&j,int status=200){r.status=status;r.set_header("Cache-Control","no-store");r.set_content(j.dump(-1,' ',false,J::error_handler_t::replace),"application/json; charset=utf-8");}
static I param(const httplib::Request&r,const char*k){auto s=r.get_param_value(k);check(std::regex_match(s,std::regex("[1-9][0-9]{0,17}")),"Invalid ID");return std::stoll(s);}

static std::string html(std::string s){std::string o;for(char c:s){switch(c){case '&':o+="&amp;";break;case '<':o+="&lt;";break;case '>':o+="&gt;";break;case '"':o+="&quot;";break;case '\'':o+="&#39;";break;default:o+=c;}}return o;}
static std::string safeJson(const J&j){auto s=j.dump(-1,' ',false,J::error_handler_t::replace);std::string o;for(char c:s){if(c=='<')o+="\\u003c";else if(c=='>')o+="\\u003e";else if(c=='&')o+="\\u0026";else o+=c;}return o;}
static std::string renderTemplate(const std::string&s,const std::map<std::string,std::string>&v){static const std::regex token("@@([A-Z]+)@@");std::string out;size_t pos=0;for(std::sregex_iterator it(s.begin(),s.end(),token),end;it!=end;++it){out+=s.substr(pos,it->position()-pos);auto f=v.find((*it)[1].str());if(f!=v.end())out+=f->second;pos=it->position()+it->length();}return out+s.substr(pos);}

class App{
 DB db;std::mutex mutex;J cfg;fs::path root,voiceDir,appDir,syncDataDir,syncConfig,syncLog;std::mutex syncMutex;std::thread syncThread;bool syncRunning=false;int syncExitCode=-1;
 J auth(const httplib::Request&r){auto t=credential(r);check(std::regex_match(t,std::regex("[a-f0-9]{64}")),"Сессия недоступна",401);auto u=db.one("SELECT u.id,u.display_name,u.role,s.csrf FROM native_sessions s JOIN users u ON u.id=s.user_id WHERE s.token_hash=? AND s.expires>? AND u.active=1 AND u.session_version=s.session_version",{hash(t),now()});check(!u.is_null(),"Сессия недоступна",401);return u;}
 void csrf(const httplib::Request&r,const J&u){check(u["role"]=="teacher"&&r.get_header_value("X-CSRF-Token")==str(u["csrf"]),"Доступ запрещён",403);}
 J groups(const J&u){return u["role"]=="teacher"?db.query("SELECT id,name FROM teaching_groups WHERE owner_id=? ORDER BY name",{u["id"]}):db.query("SELECT g.id,g.name FROM teaching_groups g JOIN teaching_members m ON m.group_id=g.id WHERE m.student_id=? ORDER BY g.name",{u["id"]});}
 void access(I group,const J&u){auto g=u["role"]=="teacher"?db.one("SELECT id FROM teaching_groups WHERE id=? AND owner_id=?",{group,u["id"]}):db.one("SELECT group_id FROM teaching_members WHERE group_id=? AND student_id=?",{group,u["id"]});check(!g.is_null(),"Группа недоступна",403);}
 J issue(const J&u,httplib::Response&r,bool bearer){auto t=randomToken(),c=randomToken();db.query("DELETE FROM native_sessions WHERE expires<=?",{now()});db.query("INSERT INTO native_sessions VALUES(?,?,?,?,?)",{hash(t),u["id"],u["session_version"],c,now()+86400000LL*30});J out={{"role",u["role"]},{"name",u["display_name"]},{"groups",groups(u)},{"csrf",c}};if(bearer)out["token"]=t;else r.set_header("Set-Cookie","MINIVR="+t+"; Path=/; HttpOnly; SameSite=Strict");return out;}
 J enroll(const httplib::Request&r,const J&in,httplib::Response&res){check(cfg.value("local_students",false)&&lan(r.remote_addr),"Локальный режим отключён",403);auto device=str(in.value("device",J()));check(std::regex_match(device,std::regex("[a-f0-9]{64}")));I g=cfg.value("group_id",0LL);DB::Tx tx(db);check(!db.one("SELECT id FROM teaching_groups WHERE id=?",{g}).is_null(),"Группа не настроена");auto name="lan-"+hash(device).substr(0,60);auto u=db.one("SELECT * FROM users WHERE username=?",{name});if(u.is_null()){auto rows=db.query("SELECT display_name FROM users WHERE username LIKE 'lan-%'");check(rows.size()<size_t(cfg.value("max_students",100)),"Лимит учащихся");I n=1;for(auto&a:rows){std::smatch m;auto s=str(a["display_name"]);if(std::regex_match(s,m,std::regex("Ученик-([0-9]{1,9})")))n=std::max(n,std::stoll(m[1])+1);}db.query("INSERT INTO users(username,display_name,password_hash,role) VALUES(?,?,?,'student')",{name,"Ученик-"+std::to_string(n),"!"});u=db.one("SELECT * FROM users WHERE username=?",{name});}check(u["active"]==1&&u["role"]=="student","Устройство заблокировано",403);db.query("INSERT OR IGNORE INTO teaching_members VALUES(?,?)",{g,u["id"]});db.query("DELETE FROM native_sessions WHERE user_id=?",{u["id"]});auto out=issue(u,res,true);res.set_header("Set-Cookie","MINIVR="+str(out["token"])+"; Path=/; HttpOnly; SameSite=Strict");out["groups"]=db.query("SELECT id,name FROM teaching_groups WHERE id=?",{g});out["local"]=true;tx.commit();return out;}
 std::string media(std::string p){if(p.empty())return p;auto origin=std::string("https://vr.specdpo.ru");if(p.starts_with(origin+"/"))p.erase(0,origin.size());if(p.find("://")!=std::string::npos||p.starts_with("//"))return "";if(!p.starts_with("/"))p="/"+p;return p;}
 void field(J&v,const char*k){if(v.contains(k)&&v[k].is_string())v[k]=media(str(v[k]));}
 void assetFields(J&v){if(v.is_object()){for(auto it=v.begin();it!=v.end();++it){if(it->is_string()){auto s=str(*it);if(s.starts_with("/uploads/")||s.starts_with("/tiles/")||s.starts_with("https://vr.specdpo.ru/uploads/")||s.starts_with("https://vr.specdpo.ru/tiles/"))*it=media(s);}else if(it->is_structured())assetFields(*it);}}else if(v.is_array())for(auto&x:v)assetFields(x);}
 void scene(J&v,I id){field(v,"image");field(v,"preview");field(v,"scene_audio");for(auto k:{"effects","guided_points","camera_keyframes"})if(v.contains(k)){v[k]=parse(str(v[k]),std::string(k)=="effects"?J::object():J::array());assetFields(v[k]);}v["tiles_manifest"]=nullptr;auto image=str(v["image"]);auto stem=fs::path(image.substr(0,image.find('?'))).stem().string();if(v["projection"]=="360"&&v["stereo"]=="mono"&&std::regex_match(stem,std::regex("[a-zA-Z0-9_.-]+"))&&fs::is_regular_file(root/"tiles"/stem/"manifest.json"))v["tiles_manifest"]="/tiles/"+stem+"/manifest.json";auto objects=db.query("SELECT id,name,file_url AS url,format,settings,sort_order FROM panorama_3d_objects WHERE panorama_id=? ORDER BY sort_order,id",{id});v["objects"]=J::array();for(auto&o:objects){o["settings"]=parse(str(o["settings"]),J::object());if(o["settings"].is_object()&&o["settings"].value("visible",true)==false)continue;field(o,"url");assetFields(o["settings"]);v["objects"].push_back(o);}}
 J catalog(const httplib::Request&r){auto a=r.get_param_value("action");if(a.empty()||a=="catalog"){auto p=db.query("SELECT id,title,description,image,preview,projection,stereo FROM panoramas WHERE published=1 ORDER BY id DESC");auto categories=db.query("SELECT c.id,c.title,c.description,c.cover,c.sort_order,(SELECT COUNT(*) FROM tours t WHERE t.category_id=c.id AND t.published=1) tour_count FROM tour_categories c WHERE c.published=1 AND EXISTS(SELECT 1 FROM tours t WHERE t.category_id=c.id AND t.published=1) ORDER BY c.sort_order,c.title,c.id");auto t=db.query("SELECT t.id,t.title,t.description,t.category_id,c.title category_title,COALESCE(NULLIF(t.cover,''),(SELECT p.preview FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=t.id AND p.published=1 ORDER BY s.sort_order,s.id LIMIT 1),'') cover,(SELECT COUNT(*) FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=t.id AND p.published=1) scene_count FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL) ORDER BY t.id DESC");for(auto&v:p){field(v,"preview");field(v,"image");}for(auto&v:categories)field(v,"cover");for(auto&v:t)field(v,"cover");return {{"version",1},{"categories",categories},{"panoramas",p},{"tours",t}};}if(a=="music"){auto t=db.query("SELECT id,title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id");for(auto&v:t)field(v,"file_path");return {{"version",1},{"tracks",t}};}I id=param(r,"id");if(a=="panorama"){auto p=db.one("SELECT id,title,description,image,preview,projection,stereo,effects FROM panoramas WHERE id=? AND published=1",{id});check(!p.is_null(),"not_found",404);scene(p,id);return {{"version",1},{"panorama",p}};}check(a=="tour");auto t=db.one("SELECT t.id,t.title,t.description,t.cover,t.start_scene_id,t.category_id,c.title category_title FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.id=? AND t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL)",{id});check(!t.is_null(),"not_found",404);field(t,"cover");auto s=db.query("SELECT s.id,s.panorama_id,COALESCE(NULLIF(s.title,''),p.title) title,p.description,s.duration_seconds,s.guided_points,s.scene_audio,s.camera_keyframes,s.geo_lat,s.geo_lng,s.start_yaw,s.start_pitch,s.start_fov,p.image,p.preview,p.projection,p.stereo,p.effects FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=? AND p.published=1 ORDER BY s.sort_order,s.id",{id});for(auto&v:s)scene(v,integer(v["panorama_id"]));auto h=db.query("SELECT h.*,target.panorama_id target_panorama_id FROM hotspots h JOIN tour_scenes s ON s.id=h.scene_id JOIN panoramas p ON p.id=s.panorama_id LEFT JOIN tour_scenes target ON target.id=h.target_scene_id WHERE s.tour_id=? AND p.published=1 ORDER BY h.id",{id});J filtered=J::array();for(auto&v:h){if(v["type"]=="scene"&&std::none_of(s.begin(),s.end(),[&](const J&x){return x["id"]==v["target_scene_id"];}))continue;if(v["type"]=="image"){field(v,"content");field(v,"depth_map");}filtered.push_back(v);}return {{"version",1},{"tour",t},{"scenes",s},{"hotspots",filtered}};}
 J state(I g,I time){auto row=db.one("SELECT state FROM group_lessons WHERE group_id=?",{g});if(row.is_null())return nullptr;J s=parse(str(row["state"]),nullptr);if(s.is_null())return s;
  if(!s.contains("test_mode")||!s.contains("has_final_quiz")){I tour=integer(s["tour"]);auto setting=db.one("SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?",{tour});if(!s.contains("test_mode"))s["test_mode"]=setting.is_null()?J("auto"):setting["launch_mode"];if(!s.contains("has_final_quiz"))s["has_final_quiz"]=integer(db.one("SELECT COUNT(*) n FROM edu_items WHERE tour_id=? AND scene_id=0 AND kind='quiz'",{tour})["n"])>0;}
  if(!s.contains("quiz_started"))s["quiz_started"]=false;
  if(!s.contains("pointer"))s["pointer"]=nullptr;
  if(s["pointer"].is_object()&&integer(s["pointer"].value("expires",J(0)))<=time)s["pointer"]=nullptr;
  if(s["status"]=="running")while(integer(s["deadline"])>0&&time>=integer(s["deadline"])){I i=integer(s["index"])+1;s["view"]=nullptr;s["pointer"]=nullptr;if(i>=I(s["scenes"].size())){s["status"]="finished";s["deadline"]=0;break;}s["index"]=i;I d=integer(s["scenes"][i]["duration"])*1000;s["deadline"]=d?integer(s["deadline"])+d:0;}
  return s;}
 I duration(const J&v){I n=integer(v);check(n>=0&&n<=3600);return n;}
 J command(I g,J s,const J&in,I time){auto a=str(in.value("action",J()));if(a=="assign"){I t=integer(in.at("tour"));auto scenes=db.query("SELECT s.id,s.panorama_id,COALESCE(s.title,p.title) title,COALESCE(s.duration_seconds,30) duration FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id JOIN tours t ON t.id=s.tour_id LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.id=? AND t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL) AND p.published=1 ORDER BY s.sort_order,s.id",{t});check(!scenes.empty(),"Экскурсия недоступна");for(auto&v:scenes)duration(v["duration"]);s={{"tour",t},{"scenes",scenes},{"index",0},{"status","ready"},{"deadline",0},{"remaining",0},{"audio",true},{"hide",false},{"cardboard",false},{"view",nullptr},{"pointer",nullptr},{"revision",0},{"lesson",randomToken(12)},{"quiz_started",false}};
   auto setting=db.one("SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?",{t});
   s["test_mode"]=setting.is_null()?J("auto"):setting["launch_mode"];
   s["has_final_quiz"]=integer(db.one("SELECT COUNT(*) n FROM edu_items WHERE tour_id=? AND scene_id=0 AND kind='quiz'",{t})["n"])>0;}else{check(!s.is_null()&&in.value("lesson",J())==s["lesson"],"Экскурсия изменилась");I i=integer(s["index"]);auto d=[&]{return duration(s["scenes"][integer(s["index"])]["duration"])*1000;};if(a=="start"){if(s["status"]=="finished"){s["index"]=0;s["quiz_started"]=false;}if(s["status"]!="running"){I n=s["status"]=="paused"?integer(s["remaining"]):d();s["deadline"]=n?time+n:0;s["status"]="running";}}else if(a=="pause"){if(s["status"]=="running"){s["remaining"]=std::max(0LL,integer(s["deadline"])-time);s["deadline"]=0;s["status"]="paused";}}else if(a=="stop"){s["status"]="ready";s["index"]=0;s["deadline"]=0;s["remaining"]=0;s["view"]=nullptr;s["quiz_started"]=false;}else if(a=="scene"){I n=integer(in.at("index"));check(n>=0&&n<I(s["scenes"].size()));s["index"]=n;s["view"]=nullptr;if(s["status"]=="finished")s["status"]="ready";s["remaining"]=d();s["deadline"]=s["status"]=="running"&&d()?time+d():0;}else if(a=="durations"){auto v=in.at("durations");check(v.is_array()&&v.size()==s["scenes"].size());I old=d();for(size_t k=0;k<v.size();k++)s["scenes"][k]["duration"]=duration(v[k]);if(old!=d()){s["remaining"]=d();s["deadline"]=s["status"]=="running"&&d()?time+d():0;}}else if(a=="audio"||a=="hide"||a=="cardboard"){check(in.at("value").is_boolean());s[a]=in["value"];}else if(a=="release"){s["view"]=nullptr;}
 else if(a=="quiz-start"){check(s.value("has_final_quiz",false)&&(s["status"]=="running"||s["status"]=="paused"||s["status"]=="finished")&&s.value("test_mode",std::string("auto"))=="manual","Итоговый тест недоступен");s["status"]="finished";s["deadline"]=0;s["remaining"]=0;s["view"]=nullptr;s["quiz_started"]=true;}
 else if(a=="pointer"){check(in.at("scene")==s["scenes"][i]["id"]);if(in.value("enabled",false)){s["pointer"]={{"scene",in["scene"]},{"yaw",std::fmod(num(in.at("yaw")),360.)},{"pitch",std::clamp(num(in.at("pitch")),-90.,90.)},{"expires",time+1800}};}else s["pointer"]=nullptr;}
 else if(a=="view"){check(in.at("scene")==s["scenes"][i]["id"]);s["view"]={{"yaw",std::fmod(num(in.at("yaw")),360.)},{"pitch",std::clamp(num(in.at("pitch")),-85.,85.)},{"fov",std::clamp(num(in.at("fov")),30.,95.)},{"stamp",randomToken(8)}};}else if(a=="ink"||a=="ink-undo"||a=="ink-clear"){check(in.at("scene")==s["scenes"][i]["id"]);auto key=std::to_string(integer(in["scene"]));if(!s.contains("ink")||!s["ink"].is_object())s["ink"]=J::object();auto& strokes=s["ink"][key];if(!strokes.is_array())strokes=J::array();if(a=="ink-clear")strokes=J::array();else if(a=="ink-undo"){if(!strokes.empty())strokes.erase(strokes.end()-1);}else{auto v=in.at("stroke");check(std::regex_match(str(v.at("color")),std::regex("#[a-fA-F0-9]{6}")));double w=num(v.at("width"));check(w>=.1&&w<=3);auto p=v.at("points");check(p.is_array()&&!p.empty()&&p.size()<=400&&strokes.size()<150);size_t total=p.size();for(auto&list:s["ink"])for(auto&stroke:list)total+=stroke["points"].size();check(total<=12000);for(auto&pt:p){check(pt.is_array()&&pt.size()==2);check(std::abs(num(pt[0]))<=360&&std::abs(num(pt[1]))<=90);}strokes.push_back(v);}}else throw Error(400,"Неизвестная команда");}s["revision"]=integer(s["revision"])+1;db.query("INSERT INTO group_lessons VALUES(?,?) ON CONFLICT(group_id) DO UPDATE SET state=excluded.state",{g,s.dump()});return s;}
 bool active(const J&s){return !s.is_null()&&(s["status"]=="running"||s["status"]=="paused");}
 J lesson(const httplib::Request&r){auto u=auth(r);I g=param(r,"group"),t=now();access(g,u);auto s=state(g,t);if(r.method=="POST"){csrf(r,u);check(u["role"]=="teacher","Доступ запрещён",403);DB::Tx tx(db);s=command(g,s,J::parse(r.body),t);tx.commit();}else if(u["role"]=="student")db.query("INSERT INTO classroom_presence VALUES(?,?,?) ON CONFLICT(group_id,student_id) DO UPDATE SET last_seen=excluded.last_seen WHERE last_seen<=excluded.last_seen-5000",{g,u["id"],t});J out={{"state",s},{"now",t},{"voice",active(s)?db.query("SELECT id,created FROM classroom_voice WHERE group_id=? AND lesson=? AND created>=? ORDER BY id",{g,s["lesson"],t-600000}):J::array()}};if(u["role"]=="teacher"){auto m=db.query("SELECT u.id,u.display_name,p.last_seen FROM teaching_members m JOIN users u ON u.id=m.student_id LEFT JOIN classroom_presence p ON p.group_id=m.group_id AND p.student_id=m.student_id WHERE m.group_id=? AND u.role='student' ORDER BY u.display_name",{g});for(auto&v:m)v["online"]=!v["last_seen"].is_null()&&t-integer(v["last_seen"])<=20000;out["members"]=m;}return out;}
 J education(const httplib::Request&r){
  auto u=auth(r);I tour=param(r,"tour"),g=r.has_param("group")?param(r,"group"):0,t=now();
  J s=nullptr;if(g){access(g,u);s=state(g,t);check(!s.is_null()&&integer(s["tour"])==tour,"Экскурсия изменилась",409);}
  auto action=r.get_param_value("action");if(action.empty())action="items";
  if(r.method=="POST")check(r.get_header_value("X-CSRF-Token")==str(u["csrf"]),"Неверный токен",403);
  if(action=="gaze"&&r.method=="POST"){
   check(g>0&&u["role"]=="student"&&active(s),"Только ученик активного занятия",403);
   auto in=J::parse(r.body);check(in.is_object()&&in.value("lesson",J())==s["lesson"]&&integer(in.value("scene",J(0)))==integer(s["scenes"][integer(s["index"])]["id"]),"Занятие изменилось",409);
   double yaw=num(in.at("yaw")),pitch=num(in.at("pitch"));check(yaw>=-180&&yaw<=180&&pitch>=-90&&pitch<=90,"Неверные координаты");
   db.query("INSERT INTO edu_gaze(group_id,student_id,lesson,scene_id,yaw,pitch,seen) VALUES(?,?,?,?,?,?,?) ON CONFLICT(group_id,student_id) DO UPDATE SET lesson=excluded.lesson,scene_id=excluded.scene_id,yaw=excluded.yaw,pitch=excluded.pitch,seen=excluded.seen",{g,u["id"],s["lesson"],in["scene"],yaw,pitch,t});
   return {{"ok",true}};
  }
  if(action=="gaze"&&r.method=="GET"){
   check(g>0&&u["role"]=="teacher","Только преподаватель",403);
   return {{"members",db.query("SELECT u.display_name,g.yaw,g.pitch FROM edu_gaze g JOIN teaching_members m ON m.group_id=g.group_id AND m.student_id=g.student_id JOIN users u ON u.id=g.student_id WHERE g.group_id=? AND g.lesson=? AND g.scene_id=? AND g.seen>=?",{g,s["lesson"],s["scenes"][integer(s["index"])]["id"],t-5000})}};
  }
  if(action=="items"&&r.method=="GET"){
   if(g)check((s["status"]=="running"||s["status"]=="paused")||(s["status"]=="finished"&&(s.value("test_mode",std::string("auto"))=="auto"||s.value("quiz_started",false))),"Тест пока недоступен",403);
   auto rows=db.query("SELECT id,scene_id,kind,body FROM edu_items WHERE tour_id=? ORDER BY id",{tour});J items=J::array();
   for(auto&v:rows){J b=parse(str(v["body"]),J::object());if(!b.is_object())continue;if(str(v["kind"])=="quiz")b.erase("answer");J item={{"id",v["id"]},{"scene_id",v["scene_id"]},{"kind",v["kind"]}};item.update(b);items.push_back(std::move(item));}
   return {{"items",items},{"csrf",u["csrf"]},{"student",u["role"]=="student"},{"lesson",s.is_null()?std::string():str(s["lesson"])}};
  }
  if(action=="report"&&r.method=="GET"){
   check(g>0&&u["role"]=="teacher","Только преподаватель",403);
   check(!s.is_null()&&integer(s["tour"])==tour,"Занятие не найдено",404);
   auto rows=db.query(
    "SELECT u.id student_id,u.display_name,"
    "COUNT(DISTINCT e.id) total,"
    "COUNT(DISTINCT a.item_id) answered,"
    "COALESCE(SUM(CASE WHEN a.correct=1 THEN 1 ELSE 0 END),0) correct,"
    "COALESCE(SUM(a.points),0) points "
    "FROM teaching_members m JOIN users u ON u.id=m.student_id "
    "LEFT JOIN edu_items e ON e.tour_id=? AND e.scene_id=0 AND e.kind='quiz' "
    "LEFT JOIN (SELECT item_id,student_id,group_id,tour_id,lesson,MAX(correct) correct,MAX(points) points "
    "FROM edu_attempts WHERE group_id=? AND tour_id=? AND lesson=? "
    "GROUP BY item_id,student_id,group_id,tour_id,lesson) a "
    "ON a.item_id=e.id AND a.student_id=u.id AND a.group_id=m.group_id "
    "WHERE m.group_id=? AND u.role='student' "
    "GROUP BY u.id,u.display_name ORDER BY u.display_name",
    {tour,g,tour,str(s["lesson"]),g});
   return {{"lesson",s["lesson"]},{"tour",tour},{"status",s["status"]},{"rows",rows}};
  }
  if(action=="answer"&&r.method=="POST"){
   check(g>0&&u["role"]=="student","Только ученик может отвечать",403);
   auto in=J::parse(r.body);check(in.is_object()&&in.value("lesson",J())==s["lesson"],"Занятие изменилось",409);
   I item=integer(in.at("item"));auto row=db.one("SELECT id,scene_id,kind,body FROM edu_items WHERE id=? AND tour_id=?",{item,tour});check(!row.is_null(),"Задание не найдено",404);
   I scene=integer(row["scene_id"]);std::string kind=str(row["kind"]);J b=parse(str(row["body"]),J::object());bool final=scene==0;
   if(final)check(s["status"]=="finished"&&(s.value("test_mode",std::string("auto"))=="auto"||s.value("quiz_started",false))&&kind=="quiz","Итоговый тест не запущен",403);
   else check(active(s)&&scene==integer(s["scenes"][integer(s["index"])]["id"]),"Задание не относится к текущей панораме",409);
   bool correct=false;
   if(kind=="quiz"){I answer=integer(in.at("answer"));check(b.contains("options")&&answer>=0&&answer<I(b["options"].size()),"Неверный ответ");correct=answer==integer(b["answer"]);}
   else if(kind=="find"){
    double yaw=num(in.at("yaw")),pitch=num(in.at("pitch"));check(yaw>=-180&&yaw<=180&&pitch>=-90&&pitch<=90,"Неверные координаты");
    if(b.contains("polygon")&&b["polygon"].is_array()&&b["polygon"].size()>=3){
     auto wrap=[](double x){return std::fmod(std::fmod(x+180.,360.)+360.,360.)-180.;};
     std::vector<std::pair<double,double>> pts;double prev=num(b["polygon"][0][0]);for(auto&p:b["polygon"]){double x=prev+wrap(num(p[0])-prev);pts.emplace_back(x,num(p[1]));prev=x;}
     double center=0;for(auto&p:pts)center+=p.first;center/=pts.size();double x=center+wrap(yaw-center);bool inside=false;
     for(size_t a=0,z=pts.size()-1;a<pts.size();z=a++){auto [ax,ay]=pts[z];auto [bx,by]=pts[a];if((ay>pitch)!=(by>pitch)&&x<(bx-ax)*(pitch-ay)/(by-ay)+ax)inside=!inside;}correct=inside;
    }else{
     constexpr double rad=3.14159265358979323846/180.;double y=yaw*rad,p=pitch*rad,ty=num(b.at("yaw"))*rad,tp=num(b.at("pitch"))*rad;
     double dot=std::sin(tp)*std::sin(p)+std::cos(tp)*std::cos(p)*std::cos(y-ty);double distance=std::acos(std::clamp(dot,-1.,1.))/rad;correct=distance<=num(b.value("radius",J(8)));
    }
   }else throw Error(400,"Это задание не требует ответа");
   I points=correct?integer(b.value("points",J(1))):0;
   db.query("INSERT INTO edu_attempts(item_id,student_id,group_id,tour_id,lesson,correct,points,created_at) VALUES(?,?,?,?,?,?,?,?)",{item,u["id"],g,tour,s["lesson"],correct?1:0,points,t});
   return {{"correct",correct},{"points",points}};
  }
  throw Error(405,"Неизвестная операция");
 }
 void voice(const httplib::Request&r,httplib::Response&res){auto u=auth(r);I g=param(r,"group"),t=now();access(g,u);auto s=state(g,t);check(active(s),"Нет активной экскурсии",404);if(r.method=="POST"){csrf(r,u);check(r.get_param_value("lesson")==str(s["lesson"]));auto&b=r.body;check(b.size()>=12&&b.size()<=1048576);std::string mime;if(b.starts_with("OggS"))mime="audio/ogg";else if(b.substr(4,4)=="ftyp")mime="audio/mp4";else if(b.substr(0,4)==std::string("\x1a\x45\xdf\xa3",4))mime="audio/webm";else throw Error(400,"Неверный формат");auto recent=db.one("SELECT COUNT(*) n,MAX(created) last FROM classroom_voice WHERE group_id=? AND created>=?",{g,t-600000});check(integer(recent["n"])<60&&(recent["last"].is_null()||t-integer(recent["last"])>=1500),"Слишком частая отправка",429);for(auto&old:db.query("SELECT token FROM classroom_voice WHERE created<? LIMIT 100",{t-600000})){auto token=str(old["token"]);if(std::regex_match(token,std::regex("[a-f0-9]{48}")))fs::remove(voiceDir/token);}db.query("DELETE FROM classroom_voice WHERE created<?",{t-600000});auto token=randomToken(24);std::ofstream f(voiceDir/token,std::ios::binary);f.write(b.data(),b.size());f.close();check(bool(f),"Ошибка записи",500);try{db.query("INSERT INTO classroom_voice(group_id,lesson,token,mime,created) VALUES(?,?,?,?,?)",{g,s["lesson"],token,mime,t});}catch(...){fs::remove(voiceDir/token);throw;}reply(res,{{"id",sqlite3_last_insert_rowid(db.p)}});}else{auto v=db.one("SELECT token,mime FROM classroom_voice WHERE id=? AND group_id=? AND lesson=? AND created>=?",{param(r,"id"),g,s["lesson"],t-600000});check(!v.is_null(),"not_found",404);auto token=str(v["token"]);check(std::regex_match(token,std::regex("[a-f0-9]{48}")),"not_found",404);res.set_header("Cache-Control","no-store");res.set_content(read(voiceDir/token),str(v["mime"]).c_str());}}
 J musicTracks(){auto t=db.query("SELECT id,title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id");for(auto&v:t)field(v,"file_path");return t;}
 fs::path syncScript()const{
  std::vector<fs::path> candidates={appDir/"scripts"/"sync_site_apply_windows.py",appDir.parent_path()/"scripts"/"sync_site_apply_windows.py",appDir.parent_path().parent_path()/"server-native"/"scripts"/"sync_site_apply_windows.py"};
  for(const auto&p:candidates)if(fs::is_regular_file(p))return fs::canonical(p);
  return {};
 }
 static std::string quoteCommandPath(const fs::path&p){return "\""+fs::absolute(p).string()+"\"";}
 void siteSync(const httplib::Request&r,httplib::Response&res){
  auto u=auth(r);check(u["role"]=="teacher","Только преподаватель может запускать синхронизацию",403);
  auto action=r.get_param_value("action");
  if(r.method=="GET"&&action=="status"){
   std::lock_guard guard(syncMutex);std::string logText;
   if(fs::is_regular_file(syncLog)){std::ifstream f(syncLog,std::ios::binary);if(f){f.seekg(0,std::ios::end);auto n=static_cast<std::streamoff>(f.tellg());if(n>65536)f.seekg(n-std::streamoff(65536),std::ios::beg);else f.seekg(0);logText.assign(std::istreambuf_iterator<char>(f),{});}}
   std::string savedSite="https://vr.specdpo.ru";if(fs::is_regular_file(syncConfig)){auto saved=parse(read(syncConfig),J::object());savedSite=str(saved.value("site",J(savedSite)));}reply(res,{{"configured",fs::is_regular_file(syncConfig)},{"site",savedSite},{"running",syncRunning},{"exit_code",syncExitCode<0?J(nullptr):J(syncExitCode)},{"log",logText}});return;
  }
  check(r.method=="POST"&&action=="start","Method not allowed",405);csrf(r,u);
  J in=parse(r.body,J::object());check(in.is_object(),"Invalid request");
  std::string site=in.value("site",std::string("https://vr.specdpo.ru"));while(!site.empty()&&site.back()=='/')site.pop_back();
  std::string token=in.value("token",std::string());
  if(token.empty()&&fs::is_regular_file(syncConfig)){auto saved=parse(read(syncConfig),J::object());token=str(saved.value("token",J()));}
  check(std::regex_match(site,std::regex("https://[A-Za-z0-9.-]+(:[0-9]{1,5})?")),"Укажите HTTPS-адрес сайта без пути");
  check(std::regex_match(token,std::regex("[a-f0-9]{64}")),"Введите токен синхронизации с сайта");
  auto script=syncScript();check(!script.empty(),"Не найден scripts/sync_site_apply_windows.py. Обновите папку server-native/scripts.",500);
  fs::create_directories(syncDataDir);
  auto configTmp=syncConfig;configTmp+=".tmp";
  {std::ofstream f(configTmp,std::ios::binary|std::ios::trunc);check(bool(f),"Не удалось сохранить настройки синхронизации",500);f<<J{{"site",site},{"token",token},{"database",cfg.value("database",std::string("data/minivr.sqlite"))},{"media_root",cfg.value("media_root",std::string("public"))}}.dump(2);f.close();check(bool(f),"Не удалось сохранить настройки синхронизации",500);}
  std::error_code ec;fs::rename(configTmp,syncConfig,ec);if(ec){fs::remove(syncConfig,ec);ec.clear();fs::rename(configTmp,syncConfig,ec);}check(!ec,"Не удалось заменить настройки синхронизации",500);std::error_code permError;fs::permissions(syncConfig,fs::perms::owner_read|fs::perms::owner_write,fs::perm_options::replace,permError);
  auto schema=fs::path(cfg.value("schema",std::string("schema.sql")));if(schema.is_relative())schema=appDir/schema;
  std::string command;
#ifdef _WIN32
  command=(std::system("where py >nul 2>nul")==0?"py -3 ":"python ");
#else
  command="python3 ";
#endif
  command+=quoteCommandPath(script)+" --config "+quoteCommandPath(syncConfig)+" --root "+quoteCommandPath(appDir)+" --schema "+quoteCommandPath(schema)+" --delay 20 > "+quoteCommandPath(syncLog)+" 2>&1";
  {
   std::lock_guard guard(syncMutex);check(!syncRunning,"Синхронизация уже выполняется",409);
   if(syncThread.joinable())syncThread.join();
   syncExitCode=-1;syncRunning=true;
   syncThread=std::thread([this,command](){int code=std::system(command.c_str());std::lock_guard done(syncMutex);syncExitCode=code;syncRunning=false;std::ofstream f(syncLog,std::ios::binary|std::ios::app);if(f)f<<"\n[SYNC_EXIT_CODE] "<<code<<"\n";});
  }
  reply(res,{{"ok",true},{"running",true},{"site",site}});
 }
 void page(const httplib::Request&r,httplib::Response&res){
  try{std::lock_guard l(mutex);check(lan(r.remote_addr),"LAN only",403);
   auto index=fs::path(cfg.value("web_index",std::string("web/index.html")));auto dir=index.parent_path();
   std::map<std::string,std::string> v{{"TRACKS",safeJson(musicTracks())}};std::string file="index.html";
   if(r.path=="/classroom"||r.path=="/classroom.php"||r.path=="/login"||r.path=="/login.php")file="classroom.html";else if(r.path=="/student"||r.path=="/student.php")file="student.html";
   else if(r.path=="/tour"||r.path=="/tour.php"||r.path=="/viewer"||r.path=="/viewer.php"){
    bool isTour=r.path.starts_with("/tour");I id=param(r,"id");I tid=isTour?id:(r.has_param("tour")?param(r,"tour"):0);J data,p,hot=J::array(),scenes=J::array();I sid=0,idx=-1;
    if(tid){httplib::Request q;q.params.emplace("action","tour");q.params.emplace("id",std::to_string(tid));data=catalog(q);scenes=data["scenes"];check(!scenes.empty(),"Экскурсия пуста",404);}
    if(isTour){file="tour.html";auto t=data["tour"];auto first=scenes[0];for(auto&s:scenes)if(s["id"]==t["start_scene_id"])first=s;v["TITLE"]=html(str(t["title"]));auto categoryTitle=str(t["category_title"]);v["CATEGORY"]=html(categoryTitle.empty()?"ВИРТУАЛЬНАЯ ЭКСКУРСИЯ":categoryTitle);v["DESCRIPTION"]=html(str(t["description"]));v["START"]="/viewer.php?id="+first["panorama_id"].dump()+"&amp;tour="+std::to_string(tid)+"&amp;scene="+first["id"].dump();v["TOURJSON"]=safeJson(data);}
    else{file="viewer.html";if(tid){sid=param(r,"scene");for(size_t i=0;i<scenes.size();i++)if(scenes[i]["id"]==sid&&scenes[i]["panorama_id"]==id){p=scenes[i];idx=I(i);break;}check(idx>=0,"Панорама недоступна",404);for(auto&h:data["hotspots"])if(h["scene_id"]==sid)hot.push_back(h);}
     else{httplib::Request q;q.params.emplace("action","panorama");q.params.emplace("id",std::to_string(id));p=catalog(q)["panorama"];}
     J objects=J::array();for(auto&o:p["objects"]){J s=o["settings"].is_object()?o["settings"]:J::object();for(auto k:{"id","name","url","format"})s[k]=o[k];objects.push_back(s);}
     for(auto& s:scenes){if(s["effects"].is_object())s["effects"]=s["effects"].dump();}
     for(auto k:{"title","image","projection","stereo"}){std::string upper=k;for(auto&c:upper)c=char(std::toupper(static_cast<unsigned char>(c)));v[upper]=html(str(p[k]));}
     v["CLASSROOM"]=r.has_param("classroom")&&r.get_param_value("classroom")!="0"?"1":"0";v["BACK"]=tid?"/tour.php?id="+std::to_string(tid):"/";v["TOUR"]=std::to_string(tid);v["SCENE"]=std::to_string(sid);v["TILES"]=html(str(p["tiles_manifest"]));v["EFFECTS"]=html(p["effects"].dump());v["OBJECTS"]=html(objects.dump());v["MUSIC"]=p["effects"].is_object()&&p["effects"].contains("musicTrackId")&&p["effects"]["musicTrackId"].is_number_integer()?p["effects"]["musicTrackId"].dump():"0";v["TOURDATA"]=safeJson(J{{"scenes",scenes},{"current",idx},{"title",p["title"]},{"description",p["description"]}});v["HOTSPOTS"]=safeJson(hot);
    }
   }
   res.set_header("Cache-Control","no-store");res.set_content(renderTemplate(read(file=="index.html"?index:dir/file),v),"text/html; charset=utf-8");
  }catch(const Error&e){res.status=e.status;res.set_content(e.what(),"text/plain; charset=utf-8");}catch(const std::exception&e){std::cerr<<e.what()<<'\n';res.status=500;res.set_content("Ошибка сервера","text/plain; charset=utf-8");}
 }

public:
 explicit App(J conf):db(conf.at("database").get<std::string>()),cfg(std::move(conf)),root(fs::canonical(cfg.at("media_root").get<std::string>())),voiceDir(cfg.value("voice_dir",std::string("data/voice"))),appDir(cfg.value("_app_dir",fs::current_path().string())){auto dbPath=fs::path(cfg.at("database").get<std::string>());if(dbPath.is_relative())dbPath=appDir/dbPath;syncDataDir=dbPath.parent_path();syncConfig=syncDataDir/"site-sync.json";syncLog=syncDataDir/"site-sync.log";db.exec(read(cfg.value("schema",std::string("schema.sql"))));auto columns=db.query("PRAGMA table_info(tours)");bool hasCategory=false;for(const auto&column:columns)if(str(column.value("name",J()))=="category_id")hasCategory=true;if(!hasCategory)db.exec("ALTER TABLE tours ADD COLUMN category_id INTEGER DEFAULT NULL");db.exec("CREATE INDEX IF NOT EXISTS native_tour_category ON tours(category_id,published)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_items(id INTEGER PRIMARY KEY AUTOINCREMENT,tour_id INTEGER NOT NULL,scene_id INTEGER NOT NULL,kind TEXT NOT NULL,body TEXT NOT NULL)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_attempts(id INTEGER PRIMARY KEY AUTOINCREMENT,item_id INTEGER NOT NULL,student_id INTEGER NOT NULL,group_id INTEGER NOT NULL,tour_id INTEGER NOT NULL,lesson TEXT NOT NULL,correct INTEGER NOT NULL,points INTEGER NOT NULL,created_at INTEGER NOT NULL)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_gaze(group_id INTEGER NOT NULL,student_id INTEGER NOT NULL,lesson TEXT NOT NULL,scene_id INTEGER NOT NULL,yaw REAL NOT NULL,pitch REAL NOT NULL,seen INTEGER NOT NULL,PRIMARY KEY(group_id,student_id))");
  db.exec("CREATE TABLE IF NOT EXISTS edu_tour_settings(tour_id INTEGER PRIMARY KEY,launch_mode TEXT NOT NULL DEFAULT 'auto')");
  fs::create_directories(voiceDir);}
 ~App(){if(syncThread.joinable())syncThread.join();}
 std::string liveSnapshot(std::string ip,std::string target,std::string cookieHeader){
  std::lock_guard l(mutex);check(lan(ip),"LAN only",403);
  std::smatch m;check(std::regex_match(target,m,std::regex("/ws\\?group=([1-9][0-9]{0,17})")));
  httplib::Request r;r.method="GET";r.remote_addr=ip;r.params.emplace("group",m[1].str());r.headers.emplace("Cookie",cookieHeader);
  return lesson(r).dump(-1,' ',false,J::error_handler_t::replace);
 }
 void setup(httplib::Server&server){
  for(auto path:{"/","/index.php","/classroom","/classroom.php","/login","/login.php","/student","/student.php","/tour","/tour.php","/viewer","/viewer.php"})server.Get(path,[this](const auto&r,auto&res){page(r,res);});
  auto webDir=fs::path(cfg.value("web_index",std::string("web/index.html"))).parent_path();
  for(auto folder:{"assets","native"})if(fs::is_directory(webDir/folder))server.set_mount_point(std::string("/")+folder,(webDir/folder).string());
  server.Get("/api/server-info",[this](const httplib::Request&r,httplib::Response&res){if(!lan(r.remote_addr)){res.status=403;return;}reply(res,{{"ws_port",cfg.value("ws_port",8081)}});});
  auto handler=[this](const httplib::Request&r,httplib::Response&res){try{std::lock_guard l(mutex);check(lan(r.remote_addr),"LAN only",403);if(r.path=="/api/site-sync.php"){siteSync(r,res);return;}else if(r.path=="/api/mobile.php"){check(r.method=="GET","Method not allowed",405);reply(res,catalog(r));}else if(r.path=="/api/group-lesson.php"){reply(res,lesson(r));}else if(r.path=="/api/classroom-voice.php"){voice(r,res);}else if(r.path=="/api/education.php"){reply(res,education(r));}else{auto a=r.get_param_value("action");bool student=r.path=="/api/student.php";if(a=="local"&&student&&r.method=="POST"){reply(res,enroll(r,J::parse(r.body),res));return;}if(a=="login"&&r.method=="POST"){auto in=J::parse(r.body);auto u=db.one("SELECT * FROM users WHERE username=?",{str(in.at("username"))});auto pw=str(in.at("password"));check(!pw.empty()&&pw.size()<=1024&&!u.is_null()&&u["active"]==1&&u["role"]==(student?J("student"):in.at("role")),"Неверный логин или пароль",401);auto h=str(u["password_hash"]);
#ifdef _WIN32
      check(h.size()==60 && (h.rfind("$2y$",0)==0 || h.rfind("$2b$",0)==0 || h.rfind("$2a$",0)==0) && bcrypt_checkpw(pw.c_str(),h.c_str())==0,"Неверный логин или пароль",401);
#else
      crypt_data cd{};const char* result=crypt_r(pw.c_str(),h.c_str(),&cd);check(result&&h==result,"Неверный логин или пароль",401);
#endif
      reply(res,issue(u,res,student));return;}auto u=auth(r);if(a=="logout"&&r.method=="POST"){if(!student)csrf(r,u);db.query("DELETE FROM native_sessions WHERE token_hash=?",{hash(credential(r))});res.set_header("Set-Cookie","MINIVR=; Max-Age=0; Path=/; HttpOnly; SameSite=Strict");reply(res,{{"ok",true}});}else if(r.method=="GET"&&(a.empty()||a=="groups"||a=="session"))reply(res,{{"name",u["display_name"]},{"role",u["role"]},{"groups",groups(u)},{"csrf",u["csrf"]}});else throw Error(405,"Method not allowed");}}catch(const Error&e){reply(res,{{"error",e.what()},{"code",e.status==401?"session_invalid":"request_failed"}},e.status);}catch(const J::exception&){reply(res,{{"error","Invalid JSON or parameters"}},400);}catch(const std::exception&e){std::cerr<<e.what()<<'\n';reply(res,{{"error","Server error"}},500);}};
  for(auto path:{"/api/mobile.php","/api/student.php","/api/desktop-session.php","/api/group-lesson.php","/api/classroom-voice.php","/api/education.php","/api/site-sync.php"}){server.Get(path,handler);server.Post(path,handler);}
  // Serve media explicitly instead of relying on cpp-httplib mount points.
  // This is reliable with Windows drive paths and nested tile directories.
  server.Get(R"(/(uploads|tiles)/(.+))",[this](const httplib::Request&r,httplib::Response&res){
   std::cerr<<"[MEDIA] request "<<r.path<<std::endl;
   try{
    const auto folder=r.matches[1].str();
    const auto relative=fs::path(r.matches[2].str());
    check(!relative.empty()&&!relative.is_absolute(), "Invalid media path",400);
    for(const auto&part:relative)check(part!=".."&&part!=".", "Invalid media path",400);
    const auto base=fs::canonical(root/folder);
    const auto candidate=(base/relative).lexically_normal();
    const auto relLex=fs::relative(candidate,base);
    check(!relLex.empty()&&!relLex.is_absolute()&&*relLex.begin()!="..","Invalid media path",403);
    // Missing media is a normal 404; canonical() throws for nonexistent paths.
    if(!fs::exists(candidate)||!fs::is_regular_file(candidate)){
      std::cerr<<"[MEDIA] missing file: "<<candidate.string()<<std::endl;
      res.status=404;
      res.set_content("Media file not found","text/plain; charset=utf-8");
      return;
    }
    const auto file=fs::canonical(candidate);
    std::cerr<<"[MEDIA] resolved "<<file.string()<<std::endl;
    const auto rel=fs::relative(file,base);
    check(!rel.empty()&&!rel.is_absolute()&&*rel.begin()!="..","Invalid media path",403);
    auto ext=file.extension().string();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
    std::string mime="application/octet-stream";
    if(ext==".webp")mime="image/webp";else if(ext==".jpg"||ext==".jpeg")mime="image/jpeg";else if(ext==".png")mime="image/png";else if(ext==".glb")mime="model/gltf-binary";else if(ext==".gltf")mime="model/gltf+json";else if(ext==".mp3")mime="audio/mpeg";else if(ext==".m4a")mime="audio/mp4";else if(ext==".ogg")mime="audio/ogg";else if(ext==".wav")mime="audio/wav";else if(ext==".mp4")mime="video/mp4";
    res.set_header("Cache-Control","public, max-age=3600");
    res.set_header("X-Content-Type-Options","nosniff");
    res.set_content(read(file),mime.c_str());
   }catch(const Error&e){res.status=e.status;res.set_content(e.what(),"text/plain; charset=utf-8");}
    catch(const std::exception&e){std::cerr<<e.what()<<'\n';res.status=404;res.set_content("Media file not found","text/plain; charset=utf-8");}
  });
  server.set_file_extension_and_mimetype_mapping("webp","image/webp");server.set_file_extension_and_mimetype_mapping("glb","model/gltf-binary");server.set_file_extension_and_mimetype_mapping("gltf","model/gltf+json");server.set_file_extension_and_mimetype_mapping("m4a","audio/mp4");
  server.Get("/health",[](const auto&,auto&r){reply(r,{{"ok",true},{"server","minivr-native"}});});
 }
};
int main(int argc,char**argv){try{
 if(argc!=2){std::cerr<<"Usage: minivr-server config.json\n";return 2;}
 const fs::path configFile=fs::absolute(fs::path(argv[1])).lexically_normal();
 const fs::path base=configFile.parent_path();
 auto cfg=J::parse(read(configFile));
 check(cfg.is_object(),"Configuration must be a JSON object");
 const std::pair<const char*,const char*> defaults[]={{"database","data/minivr.sqlite"},{"schema","schema.sql"},{"media_root","public"},{"voice_dir","data/voice"},{"web_index","web/index.html"}};
 for(const auto&entry:defaults)if(!cfg.contains(entry.first)||!cfg[entry.first].is_string()||str(cfg[entry.first]).empty())cfg[entry.first]=entry.second;
 for(const auto&entry:defaults){fs::path p=cfg.at(entry.first).get<std::string>();if(p.is_relative())p=base/p;cfg[entry.first]=fs::absolute(p).lexically_normal().string();}
 cfg["_app_dir"]=base.string();
 fs::create_directories(fs::path(cfg.at("database").get<std::string>()).parent_path());
 const fs::path mediaRoot=cfg.at("media_root").get<std::string>();
 fs::create_directories(mediaRoot/"uploads");fs::create_directories(mediaRoot/"tiles");
 fs::create_directories(cfg.at("voice_dir").get<std::string>());
 App app(cfg);
 if(checkTeacher){std::cout<<(app.hasTeacher()?"yes":"no")<<"\\n";return 0;}
 if(bootstrap){app.bootstrapTeacher(argv[3],argv[4],argv[5],argv[6]);return 0;}
 httplib::Server server;
 server.new_task_queue=[n=std::clamp(cfg.value("threads",8),2,32)]{return new httplib::ThreadPool(n);};
 server.set_payload_max_length(1048576);server.set_read_timeout(10,0);server.set_write_timeout(30,0);app.setup(server);
 int wsPort=cfg.value("ws_port",8081);std::unique_ptr<live::Server> liveServer;
 if(wsPort>0&&wsPort<=65535)liveServer=std::make_unique<live::Server>(cfg.value("bind",std::string("127.0.0.1")),wsPort,[&app](auto ip,auto target,auto cookie){return app.liveSnapshot(ip,target,cookie);});
 std::cerr<<"[START] config="<<configFile.string()<<std::endl;
 std::cerr<<"[START] data_root="<<base.string()<<std::endl;
 std::cerr<<"[START] media_root="<<fs::canonical(mediaRoot).string()<<std::endl;
 for(const auto&name:{"uploads","tiles"}){auto p=mediaRoot/name;std::cerr<<"[START] "<<name<<" exists="<<fs::is_directory(p)<<" path="<<fs::absolute(p).string()<<std::endl;}
 std::cout<<"MiniVR native server listening\n";
 const auto bindAddress=cfg.value("bind",std::string("127.0.0.1"));
 return server.listen(bindAddress.c_str(),cfg.value("port",8080))?0:1;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
,a+1),c=encoded.find('
struct Error:std::runtime_error{int status;Error(int s,std::string m):runtime_error(std::move(m)),status(s){}};
static void check(bool ok,std::string msg="Invalid request",int status=400){if(!ok)throw Error(status,msg);}
static J parse(const std::string&s,J fallback){auto j=J::parse(s,nullptr,false);return j.is_discarded()?fallback:j;}
static std::string str(const J&j){return j.is_string()?j.get<std::string>():"";}
static I integer(const J&j){check(j.is_number_integer(),"Integer expected");return j.get<I>();}
static double num(const J&j){check(j.is_number(),"Number expected");double v=j.get<double>();check(std::isfinite(v));return v;}
static std::string read(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("Cannot read "+p.string());return {std::istreambuf_iterator<char>(f),{}};}
struct DB{
 sqlite3* p=nullptr;
 explicit DB(const std::string&name){if(sqlite3_open_v2(name.c_str(),&p,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_FULLMUTEX,nullptr)!=SQLITE_OK)throw std::runtime_error("Cannot open SQLite");sqlite3_busy_timeout(p,5000);exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;");}
 ~DB(){sqlite3_close(p);}
 void exec(const std::string&s){char*err=nullptr;if(sqlite3_exec(p,s.c_str(),nullptr,nullptr,&err)!=SQLITE_OK){std::string m=err?err:"SQLite error";sqlite3_free(err);throw std::runtime_error(m);}}
 J query(const std::string&s,J args=J::array()){
  sqlite3_stmt* raw=nullptr;if(sqlite3_prepare_v2(p,s.c_str(),-1,&raw,nullptr)!=SQLITE_OK)throw std::runtime_error(sqlite3_errmsg(p));
  std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> q(raw,sqlite3_finalize);
  int i=0;for(const auto&a:args){++i;int rc;if(a.is_null())rc=sqlite3_bind_null(raw,i);else if(a.is_number_integer())rc=sqlite3_bind_int64(raw,i,a.get<I>());else if(a.is_number())rc=sqlite3_bind_double(raw,i,a.get<double>());else{auto v=a.is_string()?str(a):a.dump();rc=sqlite3_bind_text(raw,i,v.c_str(),int(v.size()),SQLITE_TRANSIENT);}if(rc!=SQLITE_OK)throw std::runtime_error("SQLite bind");}
  J out=J::array();int rc;while((rc=sqlite3_step(raw))==SQLITE_ROW){J row=J::object();for(int c=0;c<sqlite3_column_count(raw);c++){std::string k=sqlite3_column_name(raw,c);switch(sqlite3_column_type(raw,c)){case SQLITE_INTEGER:row[k]=sqlite3_column_int64(raw,c);break;case SQLITE_FLOAT:row[k]=sqlite3_column_double(raw,c);break;case SQLITE_NULL:row[k]=nullptr;break;default:row[k]=reinterpret_cast<const char*>(sqlite3_column_text(raw,c));}}out.push_back(row);}if(rc!=SQLITE_DONE)throw std::runtime_error(sqlite3_errmsg(p));return out;
 }
 J one(const std::string&s,J a=J::array()){auto r=query(s,a);return r.empty()?J(nullptr):r[0];}
 struct Tx{DB&d;bool done=false;explicit Tx(DB&x):d(x){d.exec("BEGIN IMMEDIATE");}void commit(){d.exec("COMMIT");done=true;}~Tx(){if(!done)try{d.exec("ROLLBACK");}catch(...){}}};
};
static bool lan(const std::string&ip){int a,b,c,d;char extra;if(sscanf(ip.c_str(),"%d.%d.%d.%d%c",&a,&b,&c,&d,&extra)!=4)return ip=="::1";return a==10||a==127||(a==192&&b==168)||(a==172&&b>=16&&b<=31);}
static std::string cookie(const httplib::Request&r,const std::string&name){auto s=r.get_header_value("Cookie");std::regex re("(?:^|; *)"+name+"=([a-f0-9]{64})(?:;|$)");std::smatch m;return std::regex_search(s,m,re)?m[1].str():"";}
static std::string credential(const httplib::Request&r){auto a=r.get_header_value("Authorization");if(a.empty())a=r.get_header_value("X-MiniVR-Authorization");if(a.starts_with("Bearer "))return a.substr(7);return cookie(r,"MINIVR");}
static void reply(httplib::Response&r,const J&j,int status=200){r.status=status;r.set_header("Cache-Control","no-store");r.set_content(j.dump(-1,' ',false,J::error_handler_t::replace),"application/json; charset=utf-8");}
static I param(const httplib::Request&r,const char*k){auto s=r.get_param_value(k);check(std::regex_match(s,std::regex("[1-9][0-9]{0,17}")),"Invalid ID");return std::stoll(s);}

static std::string html(std::string s){std::string o;for(char c:s){switch(c){case '&':o+="&amp;";break;case '<':o+="&lt;";break;case '>':o+="&gt;";break;case '"':o+="&quot;";break;case '\'':o+="&#39;";break;default:o+=c;}}return o;}
static std::string safeJson(const J&j){auto s=j.dump(-1,' ',false,J::error_handler_t::replace);std::string o;for(char c:s){if(c=='<')o+="\\u003c";else if(c=='>')o+="\\u003e";else if(c=='&')o+="\\u0026";else o+=c;}return o;}
static std::string renderTemplate(const std::string&s,const std::map<std::string,std::string>&v){static const std::regex token("@@([A-Z]+)@@");std::string out;size_t pos=0;for(std::sregex_iterator it(s.begin(),s.end(),token),end;it!=end;++it){out+=s.substr(pos,it->position()-pos);auto f=v.find((*it)[1].str());if(f!=v.end())out+=f->second;pos=it->position()+it->length();}return out+s.substr(pos);}

class App{
 DB db;std::mutex mutex;J cfg;fs::path root,voiceDir,appDir,syncDataDir,syncConfig,syncLog;std::mutex syncMutex;std::thread syncThread;bool syncRunning=false;int syncExitCode=-1;
 J auth(const httplib::Request&r){auto t=credential(r);check(std::regex_match(t,std::regex("[a-f0-9]{64}")),"Сессия недоступна",401);auto u=db.one("SELECT u.id,u.display_name,u.role,s.csrf FROM native_sessions s JOIN users u ON u.id=s.user_id WHERE s.token_hash=? AND s.expires>? AND u.active=1 AND u.session_version=s.session_version",{hash(t),now()});check(!u.is_null(),"Сессия недоступна",401);return u;}
 void csrf(const httplib::Request&r,const J&u){check(u["role"]=="teacher"&&r.get_header_value("X-CSRF-Token")==str(u["csrf"]),"Доступ запрещён",403);}
 J groups(const J&u){return u["role"]=="teacher"?db.query("SELECT id,name FROM teaching_groups WHERE owner_id=? ORDER BY name",{u["id"]}):db.query("SELECT g.id,g.name FROM teaching_groups g JOIN teaching_members m ON m.group_id=g.id WHERE m.student_id=? ORDER BY g.name",{u["id"]});}
 void access(I group,const J&u){auto g=u["role"]=="teacher"?db.one("SELECT id FROM teaching_groups WHERE id=? AND owner_id=?",{group,u["id"]}):db.one("SELECT group_id FROM teaching_members WHERE group_id=? AND student_id=?",{group,u["id"]});check(!g.is_null(),"Группа недоступна",403);}
 J issue(const J&u,httplib::Response&r,bool bearer){auto t=randomToken(),c=randomToken();db.query("DELETE FROM native_sessions WHERE expires<=?",{now()});db.query("INSERT INTO native_sessions VALUES(?,?,?,?,?)",{hash(t),u["id"],u["session_version"],c,now()+86400000LL*30});J out={{"role",u["role"]},{"name",u["display_name"]},{"groups",groups(u)},{"csrf",c}};if(bearer)out["token"]=t;else r.set_header("Set-Cookie","MINIVR="+t+"; Path=/; HttpOnly; SameSite=Strict");return out;}
 J enroll(const httplib::Request&r,const J&in,httplib::Response&res){check(cfg.value("local_students",false)&&lan(r.remote_addr),"Локальный режим отключён",403);auto device=str(in.value("device",J()));check(std::regex_match(device,std::regex("[a-f0-9]{64}")));I g=cfg.value("group_id",0LL);DB::Tx tx(db);check(!db.one("SELECT id FROM teaching_groups WHERE id=?",{g}).is_null(),"Группа не настроена");auto name="lan-"+hash(device).substr(0,60);auto u=db.one("SELECT * FROM users WHERE username=?",{name});if(u.is_null()){auto rows=db.query("SELECT display_name FROM users WHERE username LIKE 'lan-%'");check(rows.size()<size_t(cfg.value("max_students",100)),"Лимит учащихся");I n=1;for(auto&a:rows){std::smatch m;auto s=str(a["display_name"]);if(std::regex_match(s,m,std::regex("Ученик-([0-9]{1,9})")))n=std::max(n,std::stoll(m[1])+1);}db.query("INSERT INTO users(username,display_name,password_hash,role) VALUES(?,?,?,'student')",{name,"Ученик-"+std::to_string(n),"!"});u=db.one("SELECT * FROM users WHERE username=?",{name});}check(u["active"]==1&&u["role"]=="student","Устройство заблокировано",403);db.query("INSERT OR IGNORE INTO teaching_members VALUES(?,?)",{g,u["id"]});db.query("DELETE FROM native_sessions WHERE user_id=?",{u["id"]});auto out=issue(u,res,true);res.set_header("Set-Cookie","MINIVR="+str(out["token"])+"; Path=/; HttpOnly; SameSite=Strict");out["groups"]=db.query("SELECT id,name FROM teaching_groups WHERE id=?",{g});out["local"]=true;tx.commit();return out;}
 std::string media(std::string p){if(p.empty())return p;auto origin=std::string("https://vr.specdpo.ru");if(p.starts_with(origin+"/"))p.erase(0,origin.size());if(p.find("://")!=std::string::npos||p.starts_with("//"))return "";if(!p.starts_with("/"))p="/"+p;return p;}
 void field(J&v,const char*k){if(v.contains(k)&&v[k].is_string())v[k]=media(str(v[k]));}
 void assetFields(J&v){if(v.is_object()){for(auto it=v.begin();it!=v.end();++it){if(it->is_string()){auto s=str(*it);if(s.starts_with("/uploads/")||s.starts_with("/tiles/")||s.starts_with("https://vr.specdpo.ru/uploads/")||s.starts_with("https://vr.specdpo.ru/tiles/"))*it=media(s);}else if(it->is_structured())assetFields(*it);}}else if(v.is_array())for(auto&x:v)assetFields(x);}
 void scene(J&v,I id){field(v,"image");field(v,"preview");field(v,"scene_audio");for(auto k:{"effects","guided_points","camera_keyframes"})if(v.contains(k)){v[k]=parse(str(v[k]),std::string(k)=="effects"?J::object():J::array());assetFields(v[k]);}v["tiles_manifest"]=nullptr;auto image=str(v["image"]);auto stem=fs::path(image.substr(0,image.find('?'))).stem().string();if(v["projection"]=="360"&&v["stereo"]=="mono"&&std::regex_match(stem,std::regex("[a-zA-Z0-9_.-]+"))&&fs::is_regular_file(root/"tiles"/stem/"manifest.json"))v["tiles_manifest"]="/tiles/"+stem+"/manifest.json";auto objects=db.query("SELECT id,name,file_url AS url,format,settings,sort_order FROM panorama_3d_objects WHERE panorama_id=? ORDER BY sort_order,id",{id});v["objects"]=J::array();for(auto&o:objects){o["settings"]=parse(str(o["settings"]),J::object());if(o["settings"].is_object()&&o["settings"].value("visible",true)==false)continue;field(o,"url");assetFields(o["settings"]);v["objects"].push_back(o);}}
 J catalog(const httplib::Request&r){auto a=r.get_param_value("action");if(a.empty()||a=="catalog"){auto p=db.query("SELECT id,title,description,image,preview,projection,stereo FROM panoramas WHERE published=1 ORDER BY id DESC");auto categories=db.query("SELECT c.id,c.title,c.description,c.cover,c.sort_order,(SELECT COUNT(*) FROM tours t WHERE t.category_id=c.id AND t.published=1) tour_count FROM tour_categories c WHERE c.published=1 AND EXISTS(SELECT 1 FROM tours t WHERE t.category_id=c.id AND t.published=1) ORDER BY c.sort_order,c.title,c.id");auto t=db.query("SELECT t.id,t.title,t.description,t.category_id,c.title category_title,COALESCE(NULLIF(t.cover,''),(SELECT p.preview FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=t.id AND p.published=1 ORDER BY s.sort_order,s.id LIMIT 1),'') cover,(SELECT COUNT(*) FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=t.id AND p.published=1) scene_count FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL) ORDER BY t.id DESC");for(auto&v:p){field(v,"preview");field(v,"image");}for(auto&v:categories)field(v,"cover");for(auto&v:t)field(v,"cover");return {{"version",1},{"categories",categories},{"panoramas",p},{"tours",t}};}if(a=="music"){auto t=db.query("SELECT id,title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id");for(auto&v:t)field(v,"file_path");return {{"version",1},{"tracks",t}};}I id=param(r,"id");if(a=="panorama"){auto p=db.one("SELECT id,title,description,image,preview,projection,stereo,effects FROM panoramas WHERE id=? AND published=1",{id});check(!p.is_null(),"not_found",404);scene(p,id);return {{"version",1},{"panorama",p}};}check(a=="tour");auto t=db.one("SELECT t.id,t.title,t.description,t.cover,t.start_scene_id,t.category_id,c.title category_title FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.id=? AND t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL)",{id});check(!t.is_null(),"not_found",404);field(t,"cover");auto s=db.query("SELECT s.id,s.panorama_id,COALESCE(NULLIF(s.title,''),p.title) title,p.description,s.duration_seconds,s.guided_points,s.scene_audio,s.camera_keyframes,s.geo_lat,s.geo_lng,s.start_yaw,s.start_pitch,s.start_fov,p.image,p.preview,p.projection,p.stereo,p.effects FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=? AND p.published=1 ORDER BY s.sort_order,s.id",{id});for(auto&v:s)scene(v,integer(v["panorama_id"]));auto h=db.query("SELECT h.*,target.panorama_id target_panorama_id FROM hotspots h JOIN tour_scenes s ON s.id=h.scene_id JOIN panoramas p ON p.id=s.panorama_id LEFT JOIN tour_scenes target ON target.id=h.target_scene_id WHERE s.tour_id=? AND p.published=1 ORDER BY h.id",{id});J filtered=J::array();for(auto&v:h){if(v["type"]=="scene"&&std::none_of(s.begin(),s.end(),[&](const J&x){return x["id"]==v["target_scene_id"];}))continue;if(v["type"]=="image"){field(v,"content");field(v,"depth_map");}filtered.push_back(v);}return {{"version",1},{"tour",t},{"scenes",s},{"hotspots",filtered}};}
 J state(I g,I time){auto row=db.one("SELECT state FROM group_lessons WHERE group_id=?",{g});if(row.is_null())return nullptr;J s=parse(str(row["state"]),nullptr);if(s.is_null())return s;
  if(!s.contains("test_mode")||!s.contains("has_final_quiz")){I tour=integer(s["tour"]);auto setting=db.one("SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?",{tour});if(!s.contains("test_mode"))s["test_mode"]=setting.is_null()?J("auto"):setting["launch_mode"];if(!s.contains("has_final_quiz"))s["has_final_quiz"]=integer(db.one("SELECT COUNT(*) n FROM edu_items WHERE tour_id=? AND scene_id=0 AND kind='quiz'",{tour})["n"])>0;}
  if(!s.contains("quiz_started"))s["quiz_started"]=false;
  if(!s.contains("pointer"))s["pointer"]=nullptr;
  if(s["pointer"].is_object()&&integer(s["pointer"].value("expires",J(0)))<=time)s["pointer"]=nullptr;
  if(s["status"]=="running")while(integer(s["deadline"])>0&&time>=integer(s["deadline"])){I i=integer(s["index"])+1;s["view"]=nullptr;s["pointer"]=nullptr;if(i>=I(s["scenes"].size())){s["status"]="finished";s["deadline"]=0;break;}s["index"]=i;I d=integer(s["scenes"][i]["duration"])*1000;s["deadline"]=d?integer(s["deadline"])+d:0;}
  return s;}
 I duration(const J&v){I n=integer(v);check(n>=0&&n<=3600);return n;}
 J command(I g,J s,const J&in,I time){auto a=str(in.value("action",J()));if(a=="assign"){I t=integer(in.at("tour"));auto scenes=db.query("SELECT s.id,s.panorama_id,COALESCE(s.title,p.title) title,COALESCE(s.duration_seconds,30) duration FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id JOIN tours t ON t.id=s.tour_id LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.id=? AND t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL) AND p.published=1 ORDER BY s.sort_order,s.id",{t});check(!scenes.empty(),"Экскурсия недоступна");for(auto&v:scenes)duration(v["duration"]);s={{"tour",t},{"scenes",scenes},{"index",0},{"status","ready"},{"deadline",0},{"remaining",0},{"audio",true},{"hide",false},{"cardboard",false},{"view",nullptr},{"pointer",nullptr},{"revision",0},{"lesson",randomToken(12)},{"quiz_started",false}};
   auto setting=db.one("SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?",{t});
   s["test_mode"]=setting.is_null()?J("auto"):setting["launch_mode"];
   s["has_final_quiz"]=integer(db.one("SELECT COUNT(*) n FROM edu_items WHERE tour_id=? AND scene_id=0 AND kind='quiz'",{t})["n"])>0;}else{check(!s.is_null()&&in.value("lesson",J())==s["lesson"],"Экскурсия изменилась");I i=integer(s["index"]);auto d=[&]{return duration(s["scenes"][integer(s["index"])]["duration"])*1000;};if(a=="start"){if(s["status"]=="finished"){s["index"]=0;s["quiz_started"]=false;}if(s["status"]!="running"){I n=s["status"]=="paused"?integer(s["remaining"]):d();s["deadline"]=n?time+n:0;s["status"]="running";}}else if(a=="pause"){if(s["status"]=="running"){s["remaining"]=std::max(0LL,integer(s["deadline"])-time);s["deadline"]=0;s["status"]="paused";}}else if(a=="stop"){s["status"]="ready";s["index"]=0;s["deadline"]=0;s["remaining"]=0;s["view"]=nullptr;s["quiz_started"]=false;}else if(a=="scene"){I n=integer(in.at("index"));check(n>=0&&n<I(s["scenes"].size()));s["index"]=n;s["view"]=nullptr;if(s["status"]=="finished")s["status"]="ready";s["remaining"]=d();s["deadline"]=s["status"]=="running"&&d()?time+d():0;}else if(a=="durations"){auto v=in.at("durations");check(v.is_array()&&v.size()==s["scenes"].size());I old=d();for(size_t k=0;k<v.size();k++)s["scenes"][k]["duration"]=duration(v[k]);if(old!=d()){s["remaining"]=d();s["deadline"]=s["status"]=="running"&&d()?time+d():0;}}else if(a=="audio"||a=="hide"||a=="cardboard"){check(in.at("value").is_boolean());s[a]=in["value"];}else if(a=="release"){s["view"]=nullptr;}
 else if(a=="quiz-start"){check(s.value("has_final_quiz",false)&&(s["status"]=="running"||s["status"]=="paused"||s["status"]=="finished")&&s.value("test_mode",std::string("auto"))=="manual","Итоговый тест недоступен");s["status"]="finished";s["deadline"]=0;s["remaining"]=0;s["view"]=nullptr;s["quiz_started"]=true;}
 else if(a=="pointer"){check(in.at("scene")==s["scenes"][i]["id"]);if(in.value("enabled",false)){s["pointer"]={{"scene",in["scene"]},{"yaw",std::fmod(num(in.at("yaw")),360.)},{"pitch",std::clamp(num(in.at("pitch")),-90.,90.)},{"expires",time+1800}};}else s["pointer"]=nullptr;}
 else if(a=="view"){check(in.at("scene")==s["scenes"][i]["id"]);s["view"]={{"yaw",std::fmod(num(in.at("yaw")),360.)},{"pitch",std::clamp(num(in.at("pitch")),-85.,85.)},{"fov",std::clamp(num(in.at("fov")),30.,95.)},{"stamp",randomToken(8)}};}else if(a=="ink"||a=="ink-undo"||a=="ink-clear"){check(in.at("scene")==s["scenes"][i]["id"]);auto key=std::to_string(integer(in["scene"]));if(!s.contains("ink")||!s["ink"].is_object())s["ink"]=J::object();auto& strokes=s["ink"][key];if(!strokes.is_array())strokes=J::array();if(a=="ink-clear")strokes=J::array();else if(a=="ink-undo"){if(!strokes.empty())strokes.erase(strokes.end()-1);}else{auto v=in.at("stroke");check(std::regex_match(str(v.at("color")),std::regex("#[a-fA-F0-9]{6}")));double w=num(v.at("width"));check(w>=.1&&w<=3);auto p=v.at("points");check(p.is_array()&&!p.empty()&&p.size()<=400&&strokes.size()<150);size_t total=p.size();for(auto&list:s["ink"])for(auto&stroke:list)total+=stroke["points"].size();check(total<=12000);for(auto&pt:p){check(pt.is_array()&&pt.size()==2);check(std::abs(num(pt[0]))<=360&&std::abs(num(pt[1]))<=90);}strokes.push_back(v);}}else throw Error(400,"Неизвестная команда");}s["revision"]=integer(s["revision"])+1;db.query("INSERT INTO group_lessons VALUES(?,?) ON CONFLICT(group_id) DO UPDATE SET state=excluded.state",{g,s.dump()});return s;}
 bool active(const J&s){return !s.is_null()&&(s["status"]=="running"||s["status"]=="paused");}
 J lesson(const httplib::Request&r){auto u=auth(r);I g=param(r,"group"),t=now();access(g,u);auto s=state(g,t);if(r.method=="POST"){csrf(r,u);check(u["role"]=="teacher","Доступ запрещён",403);DB::Tx tx(db);s=command(g,s,J::parse(r.body),t);tx.commit();}else if(u["role"]=="student")db.query("INSERT INTO classroom_presence VALUES(?,?,?) ON CONFLICT(group_id,student_id) DO UPDATE SET last_seen=excluded.last_seen WHERE last_seen<=excluded.last_seen-5000",{g,u["id"],t});J out={{"state",s},{"now",t},{"voice",active(s)?db.query("SELECT id,created FROM classroom_voice WHERE group_id=? AND lesson=? AND created>=? ORDER BY id",{g,s["lesson"],t-600000}):J::array()}};if(u["role"]=="teacher"){auto m=db.query("SELECT u.id,u.display_name,p.last_seen FROM teaching_members m JOIN users u ON u.id=m.student_id LEFT JOIN classroom_presence p ON p.group_id=m.group_id AND p.student_id=m.student_id WHERE m.group_id=? AND u.role='student' ORDER BY u.display_name",{g});for(auto&v:m)v["online"]=!v["last_seen"].is_null()&&t-integer(v["last_seen"])<=20000;out["members"]=m;}return out;}
 J education(const httplib::Request&r){
  auto u=auth(r);I tour=param(r,"tour"),g=r.has_param("group")?param(r,"group"):0,t=now();
  J s=nullptr;if(g){access(g,u);s=state(g,t);check(!s.is_null()&&integer(s["tour"])==tour,"Экскурсия изменилась",409);}
  auto action=r.get_param_value("action");if(action.empty())action="items";
  if(r.method=="POST")check(r.get_header_value("X-CSRF-Token")==str(u["csrf"]),"Неверный токен",403);
  if(action=="gaze"&&r.method=="POST"){
   check(g>0&&u["role"]=="student"&&active(s),"Только ученик активного занятия",403);
   auto in=J::parse(r.body);check(in.is_object()&&in.value("lesson",J())==s["lesson"]&&integer(in.value("scene",J(0)))==integer(s["scenes"][integer(s["index"])]["id"]),"Занятие изменилось",409);
   double yaw=num(in.at("yaw")),pitch=num(in.at("pitch"));check(yaw>=-180&&yaw<=180&&pitch>=-90&&pitch<=90,"Неверные координаты");
   db.query("INSERT INTO edu_gaze(group_id,student_id,lesson,scene_id,yaw,pitch,seen) VALUES(?,?,?,?,?,?,?) ON CONFLICT(group_id,student_id) DO UPDATE SET lesson=excluded.lesson,scene_id=excluded.scene_id,yaw=excluded.yaw,pitch=excluded.pitch,seen=excluded.seen",{g,u["id"],s["lesson"],in["scene"],yaw,pitch,t});
   return {{"ok",true}};
  }
  if(action=="gaze"&&r.method=="GET"){
   check(g>0&&u["role"]=="teacher","Только преподаватель",403);
   return {{"members",db.query("SELECT u.display_name,g.yaw,g.pitch FROM edu_gaze g JOIN teaching_members m ON m.group_id=g.group_id AND m.student_id=g.student_id JOIN users u ON u.id=g.student_id WHERE g.group_id=? AND g.lesson=? AND g.scene_id=? AND g.seen>=?",{g,s["lesson"],s["scenes"][integer(s["index"])]["id"],t-5000})}};
  }
  if(action=="items"&&r.method=="GET"){
   if(g)check((s["status"]=="running"||s["status"]=="paused")||(s["status"]=="finished"&&(s.value("test_mode",std::string("auto"))=="auto"||s.value("quiz_started",false))),"Тест пока недоступен",403);
   auto rows=db.query("SELECT id,scene_id,kind,body FROM edu_items WHERE tour_id=? ORDER BY id",{tour});J items=J::array();
   for(auto&v:rows){J b=parse(str(v["body"]),J::object());if(!b.is_object())continue;if(str(v["kind"])=="quiz")b.erase("answer");J item={{"id",v["id"]},{"scene_id",v["scene_id"]},{"kind",v["kind"]}};item.update(b);items.push_back(std::move(item));}
   return {{"items",items},{"csrf",u["csrf"]},{"student",u["role"]=="student"},{"lesson",s.is_null()?std::string():str(s["lesson"])}};
  }
  if(action=="report"&&r.method=="GET"){
   check(g>0&&u["role"]=="teacher","Только преподаватель",403);
   check(!s.is_null()&&integer(s["tour"])==tour,"Занятие не найдено",404);
   auto rows=db.query(
    "SELECT u.id student_id,u.display_name,"
    "COUNT(DISTINCT e.id) total,"
    "COUNT(DISTINCT a.item_id) answered,"
    "COALESCE(SUM(CASE WHEN a.correct=1 THEN 1 ELSE 0 END),0) correct,"
    "COALESCE(SUM(a.points),0) points "
    "FROM teaching_members m JOIN users u ON u.id=m.student_id "
    "LEFT JOIN edu_items e ON e.tour_id=? AND e.scene_id=0 AND e.kind='quiz' "
    "LEFT JOIN (SELECT item_id,student_id,group_id,tour_id,lesson,MAX(correct) correct,MAX(points) points "
    "FROM edu_attempts WHERE group_id=? AND tour_id=? AND lesson=? "
    "GROUP BY item_id,student_id,group_id,tour_id,lesson) a "
    "ON a.item_id=e.id AND a.student_id=u.id AND a.group_id=m.group_id "
    "WHERE m.group_id=? AND u.role='student' "
    "GROUP BY u.id,u.display_name ORDER BY u.display_name",
    {tour,g,tour,str(s["lesson"]),g});
   return {{"lesson",s["lesson"]},{"tour",tour},{"status",s["status"]},{"rows",rows}};
  }
  if(action=="answer"&&r.method=="POST"){
   check(g>0&&u["role"]=="student","Только ученик может отвечать",403);
   auto in=J::parse(r.body);check(in.is_object()&&in.value("lesson",J())==s["lesson"],"Занятие изменилось",409);
   I item=integer(in.at("item"));auto row=db.one("SELECT id,scene_id,kind,body FROM edu_items WHERE id=? AND tour_id=?",{item,tour});check(!row.is_null(),"Задание не найдено",404);
   I scene=integer(row["scene_id"]);std::string kind=str(row["kind"]);J b=parse(str(row["body"]),J::object());bool final=scene==0;
   if(final)check(s["status"]=="finished"&&(s.value("test_mode",std::string("auto"))=="auto"||s.value("quiz_started",false))&&kind=="quiz","Итоговый тест не запущен",403);
   else check(active(s)&&scene==integer(s["scenes"][integer(s["index"])]["id"]),"Задание не относится к текущей панораме",409);
   bool correct=false;
   if(kind=="quiz"){I answer=integer(in.at("answer"));check(b.contains("options")&&answer>=0&&answer<I(b["options"].size()),"Неверный ответ");correct=answer==integer(b["answer"]);}
   else if(kind=="find"){
    double yaw=num(in.at("yaw")),pitch=num(in.at("pitch"));check(yaw>=-180&&yaw<=180&&pitch>=-90&&pitch<=90,"Неверные координаты");
    if(b.contains("polygon")&&b["polygon"].is_array()&&b["polygon"].size()>=3){
     auto wrap=[](double x){return std::fmod(std::fmod(x+180.,360.)+360.,360.)-180.;};
     std::vector<std::pair<double,double>> pts;double prev=num(b["polygon"][0][0]);for(auto&p:b["polygon"]){double x=prev+wrap(num(p[0])-prev);pts.emplace_back(x,num(p[1]));prev=x;}
     double center=0;for(auto&p:pts)center+=p.first;center/=pts.size();double x=center+wrap(yaw-center);bool inside=false;
     for(size_t a=0,z=pts.size()-1;a<pts.size();z=a++){auto [ax,ay]=pts[z];auto [bx,by]=pts[a];if((ay>pitch)!=(by>pitch)&&x<(bx-ax)*(pitch-ay)/(by-ay)+ax)inside=!inside;}correct=inside;
    }else{
     constexpr double rad=3.14159265358979323846/180.;double y=yaw*rad,p=pitch*rad,ty=num(b.at("yaw"))*rad,tp=num(b.at("pitch"))*rad;
     double dot=std::sin(tp)*std::sin(p)+std::cos(tp)*std::cos(p)*std::cos(y-ty);double distance=std::acos(std::clamp(dot,-1.,1.))/rad;correct=distance<=num(b.value("radius",J(8)));
    }
   }else throw Error(400,"Это задание не требует ответа");
   I points=correct?integer(b.value("points",J(1))):0;
   db.query("INSERT INTO edu_attempts(item_id,student_id,group_id,tour_id,lesson,correct,points,created_at) VALUES(?,?,?,?,?,?,?,?)",{item,u["id"],g,tour,s["lesson"],correct?1:0,points,t});
   return {{"correct",correct},{"points",points}};
  }
  throw Error(405,"Неизвестная операция");
 }
 void voice(const httplib::Request&r,httplib::Response&res){auto u=auth(r);I g=param(r,"group"),t=now();access(g,u);auto s=state(g,t);check(active(s),"Нет активной экскурсии",404);if(r.method=="POST"){csrf(r,u);check(r.get_param_value("lesson")==str(s["lesson"]));auto&b=r.body;check(b.size()>=12&&b.size()<=1048576);std::string mime;if(b.starts_with("OggS"))mime="audio/ogg";else if(b.substr(4,4)=="ftyp")mime="audio/mp4";else if(b.substr(0,4)==std::string("\x1a\x45\xdf\xa3",4))mime="audio/webm";else throw Error(400,"Неверный формат");auto recent=db.one("SELECT COUNT(*) n,MAX(created) last FROM classroom_voice WHERE group_id=? AND created>=?",{g,t-600000});check(integer(recent["n"])<60&&(recent["last"].is_null()||t-integer(recent["last"])>=1500),"Слишком частая отправка",429);for(auto&old:db.query("SELECT token FROM classroom_voice WHERE created<? LIMIT 100",{t-600000})){auto token=str(old["token"]);if(std::regex_match(token,std::regex("[a-f0-9]{48}")))fs::remove(voiceDir/token);}db.query("DELETE FROM classroom_voice WHERE created<?",{t-600000});auto token=randomToken(24);std::ofstream f(voiceDir/token,std::ios::binary);f.write(b.data(),b.size());f.close();check(bool(f),"Ошибка записи",500);try{db.query("INSERT INTO classroom_voice(group_id,lesson,token,mime,created) VALUES(?,?,?,?,?)",{g,s["lesson"],token,mime,t});}catch(...){fs::remove(voiceDir/token);throw;}reply(res,{{"id",sqlite3_last_insert_rowid(db.p)}});}else{auto v=db.one("SELECT token,mime FROM classroom_voice WHERE id=? AND group_id=? AND lesson=? AND created>=?",{param(r,"id"),g,s["lesson"],t-600000});check(!v.is_null(),"not_found",404);auto token=str(v["token"]);check(std::regex_match(token,std::regex("[a-f0-9]{48}")),"not_found",404);res.set_header("Cache-Control","no-store");res.set_content(read(voiceDir/token),str(v["mime"]).c_str());}}
 J musicTracks(){auto t=db.query("SELECT id,title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id");for(auto&v:t)field(v,"file_path");return t;}
 fs::path syncScript()const{
  std::vector<fs::path> candidates={appDir/"scripts"/"sync_site_apply_windows.py",appDir.parent_path()/"scripts"/"sync_site_apply_windows.py",appDir.parent_path().parent_path()/"server-native"/"scripts"/"sync_site_apply_windows.py"};
  for(const auto&p:candidates)if(fs::is_regular_file(p))return fs::canonical(p);
  return {};
 }
 static std::string quoteCommandPath(const fs::path&p){return "\""+fs::absolute(p).string()+"\"";}
 void siteSync(const httplib::Request&r,httplib::Response&res){
  auto u=auth(r);check(u["role"]=="teacher","Только преподаватель может запускать синхронизацию",403);
  auto action=r.get_param_value("action");
  if(r.method=="GET"&&action=="status"){
   std::lock_guard guard(syncMutex);std::string logText;
   if(fs::is_regular_file(syncLog)){std::ifstream f(syncLog,std::ios::binary);if(f){f.seekg(0,std::ios::end);auto n=static_cast<std::streamoff>(f.tellg());if(n>65536)f.seekg(n-std::streamoff(65536),std::ios::beg);else f.seekg(0);logText.assign(std::istreambuf_iterator<char>(f),{});}}
   std::string savedSite="https://vr.specdpo.ru";if(fs::is_regular_file(syncConfig)){auto saved=parse(read(syncConfig),J::object());savedSite=str(saved.value("site",J(savedSite)));}reply(res,{{"configured",fs::is_regular_file(syncConfig)},{"site",savedSite},{"running",syncRunning},{"exit_code",syncExitCode<0?J(nullptr):J(syncExitCode)},{"log",logText}});return;
  }
  check(r.method=="POST"&&action=="start","Method not allowed",405);csrf(r,u);
  J in=parse(r.body,J::object());check(in.is_object(),"Invalid request");
  std::string site=in.value("site",std::string("https://vr.specdpo.ru"));while(!site.empty()&&site.back()=='/')site.pop_back();
  std::string token=in.value("token",std::string());
  if(token.empty()&&fs::is_regular_file(syncConfig)){auto saved=parse(read(syncConfig),J::object());token=str(saved.value("token",J()));}
  check(std::regex_match(site,std::regex("https://[A-Za-z0-9.-]+(:[0-9]{1,5})?")),"Укажите HTTPS-адрес сайта без пути");
  check(std::regex_match(token,std::regex("[a-f0-9]{64}")),"Введите токен синхронизации с сайта");
  auto script=syncScript();check(!script.empty(),"Не найден scripts/sync_site_apply_windows.py. Обновите папку server-native/scripts.",500);
  fs::create_directories(syncDataDir);
  auto configTmp=syncConfig;configTmp+=".tmp";
  {std::ofstream f(configTmp,std::ios::binary|std::ios::trunc);check(bool(f),"Не удалось сохранить настройки синхронизации",500);f<<J{{"site",site},{"token",token},{"database",cfg.value("database",std::string("data/minivr.sqlite"))},{"media_root",cfg.value("media_root",std::string("public"))}}.dump(2);f.close();check(bool(f),"Не удалось сохранить настройки синхронизации",500);}
  std::error_code ec;fs::rename(configTmp,syncConfig,ec);if(ec){fs::remove(syncConfig,ec);ec.clear();fs::rename(configTmp,syncConfig,ec);}check(!ec,"Не удалось заменить настройки синхронизации",500);std::error_code permError;fs::permissions(syncConfig,fs::perms::owner_read|fs::perms::owner_write,fs::perm_options::replace,permError);
  auto schema=fs::path(cfg.value("schema",std::string("schema.sql")));if(schema.is_relative())schema=appDir/schema;
  std::string command;
#ifdef _WIN32
  command=(std::system("where py >nul 2>nul")==0?"py -3 ":"python ");
#else
  command="python3 ";
#endif
  command+=quoteCommandPath(script)+" --config "+quoteCommandPath(syncConfig)+" --root "+quoteCommandPath(appDir)+" --schema "+quoteCommandPath(schema)+" --delay 20 > "+quoteCommandPath(syncLog)+" 2>&1";
  {
   std::lock_guard guard(syncMutex);check(!syncRunning,"Синхронизация уже выполняется",409);
   if(syncThread.joinable())syncThread.join();
   syncExitCode=-1;syncRunning=true;
   syncThread=std::thread([this,command](){int code=std::system(command.c_str());std::lock_guard done(syncMutex);syncExitCode=code;syncRunning=false;std::ofstream f(syncLog,std::ios::binary|std::ios::app);if(f)f<<"\n[SYNC_EXIT_CODE] "<<code<<"\n";});
  }
  reply(res,{{"ok",true},{"running",true},{"site",site}});
 }
 void page(const httplib::Request&r,httplib::Response&res){
  try{std::lock_guard l(mutex);check(lan(r.remote_addr),"LAN only",403);
   auto index=fs::path(cfg.value("web_index",std::string("web/index.html")));auto dir=index.parent_path();
   std::map<std::string,std::string> v{{"TRACKS",safeJson(musicTracks())}};std::string file="index.html";
   if(r.path=="/classroom"||r.path=="/classroom.php"||r.path=="/login"||r.path=="/login.php")file="classroom.html";else if(r.path=="/student"||r.path=="/student.php")file="student.html";
   else if(r.path=="/tour"||r.path=="/tour.php"||r.path=="/viewer"||r.path=="/viewer.php"){
    bool isTour=r.path.starts_with("/tour");I id=param(r,"id");I tid=isTour?id:(r.has_param("tour")?param(r,"tour"):0);J data,p,hot=J::array(),scenes=J::array();I sid=0,idx=-1;
    if(tid){httplib::Request q;q.params.emplace("action","tour");q.params.emplace("id",std::to_string(tid));data=catalog(q);scenes=data["scenes"];check(!scenes.empty(),"Экскурсия пуста",404);}
    if(isTour){file="tour.html";auto t=data["tour"];auto first=scenes[0];for(auto&s:scenes)if(s["id"]==t["start_scene_id"])first=s;v["TITLE"]=html(str(t["title"]));auto categoryTitle=str(t["category_title"]);v["CATEGORY"]=html(categoryTitle.empty()?"ВИРТУАЛЬНАЯ ЭКСКУРСИЯ":categoryTitle);v["DESCRIPTION"]=html(str(t["description"]));v["START"]="/viewer.php?id="+first["panorama_id"].dump()+"&amp;tour="+std::to_string(tid)+"&amp;scene="+first["id"].dump();v["TOURJSON"]=safeJson(data);}
    else{file="viewer.html";if(tid){sid=param(r,"scene");for(size_t i=0;i<scenes.size();i++)if(scenes[i]["id"]==sid&&scenes[i]["panorama_id"]==id){p=scenes[i];idx=I(i);break;}check(idx>=0,"Панорама недоступна",404);for(auto&h:data["hotspots"])if(h["scene_id"]==sid)hot.push_back(h);}
     else{httplib::Request q;q.params.emplace("action","panorama");q.params.emplace("id",std::to_string(id));p=catalog(q)["panorama"];}
     J objects=J::array();for(auto&o:p["objects"]){J s=o["settings"].is_object()?o["settings"]:J::object();for(auto k:{"id","name","url","format"})s[k]=o[k];objects.push_back(s);}
     for(auto& s:scenes){if(s["effects"].is_object())s["effects"]=s["effects"].dump();}
     for(auto k:{"title","image","projection","stereo"}){std::string upper=k;for(auto&c:upper)c=char(std::toupper(static_cast<unsigned char>(c)));v[upper]=html(str(p[k]));}
     v["CLASSROOM"]=r.has_param("classroom")&&r.get_param_value("classroom")!="0"?"1":"0";v["BACK"]=tid?"/tour.php?id="+std::to_string(tid):"/";v["TOUR"]=std::to_string(tid);v["SCENE"]=std::to_string(sid);v["TILES"]=html(str(p["tiles_manifest"]));v["EFFECTS"]=html(p["effects"].dump());v["OBJECTS"]=html(objects.dump());v["MUSIC"]=p["effects"].is_object()&&p["effects"].contains("musicTrackId")&&p["effects"]["musicTrackId"].is_number_integer()?p["effects"]["musicTrackId"].dump():"0";v["TOURDATA"]=safeJson(J{{"scenes",scenes},{"current",idx},{"title",p["title"]},{"description",p["description"]}});v["HOTSPOTS"]=safeJson(hot);
    }
   }
   res.set_header("Cache-Control","no-store");res.set_content(renderTemplate(read(file=="index.html"?index:dir/file),v),"text/html; charset=utf-8");
  }catch(const Error&e){res.status=e.status;res.set_content(e.what(),"text/plain; charset=utf-8");}catch(const std::exception&e){std::cerr<<e.what()<<'\n';res.status=500;res.set_content("Ошибка сервера","text/plain; charset=utf-8");}
 }

public:
 explicit App(J conf):db(conf.at("database").get<std::string>()),cfg(std::move(conf)),root(fs::canonical(cfg.at("media_root").get<std::string>())),voiceDir(cfg.value("voice_dir",std::string("data/voice"))),appDir(cfg.value("_app_dir",fs::current_path().string())){auto dbPath=fs::path(cfg.at("database").get<std::string>());if(dbPath.is_relative())dbPath=appDir/dbPath;syncDataDir=dbPath.parent_path();syncConfig=syncDataDir/"site-sync.json";syncLog=syncDataDir/"site-sync.log";db.exec(read(cfg.value("schema",std::string("schema.sql"))));auto columns=db.query("PRAGMA table_info(tours)");bool hasCategory=false;for(const auto&column:columns)if(str(column.value("name",J()))=="category_id")hasCategory=true;if(!hasCategory)db.exec("ALTER TABLE tours ADD COLUMN category_id INTEGER DEFAULT NULL");db.exec("CREATE INDEX IF NOT EXISTS native_tour_category ON tours(category_id,published)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_items(id INTEGER PRIMARY KEY AUTOINCREMENT,tour_id INTEGER NOT NULL,scene_id INTEGER NOT NULL,kind TEXT NOT NULL,body TEXT NOT NULL)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_attempts(id INTEGER PRIMARY KEY AUTOINCREMENT,item_id INTEGER NOT NULL,student_id INTEGER NOT NULL,group_id INTEGER NOT NULL,tour_id INTEGER NOT NULL,lesson TEXT NOT NULL,correct INTEGER NOT NULL,points INTEGER NOT NULL,created_at INTEGER NOT NULL)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_gaze(group_id INTEGER NOT NULL,student_id INTEGER NOT NULL,lesson TEXT NOT NULL,scene_id INTEGER NOT NULL,yaw REAL NOT NULL,pitch REAL NOT NULL,seen INTEGER NOT NULL,PRIMARY KEY(group_id,student_id))");
  db.exec("CREATE TABLE IF NOT EXISTS edu_tour_settings(tour_id INTEGER PRIMARY KEY,launch_mode TEXT NOT NULL DEFAULT 'auto')");
  fs::create_directories(voiceDir);}
 ~App(){if(syncThread.joinable())syncThread.join();}
 std::string liveSnapshot(std::string ip,std::string target,std::string cookieHeader){
  std::lock_guard l(mutex);check(lan(ip),"LAN only",403);
  std::smatch m;check(std::regex_match(target,m,std::regex("/ws\\?group=([1-9][0-9]{0,17})")));
  httplib::Request r;r.method="GET";r.remote_addr=ip;r.params.emplace("group",m[1].str());r.headers.emplace("Cookie",cookieHeader);
  return lesson(r).dump(-1,' ',false,J::error_handler_t::replace);
 }
 void setup(httplib::Server&server){
  for(auto path:{"/","/index.php","/classroom","/classroom.php","/login","/login.php","/student","/student.php","/tour","/tour.php","/viewer","/viewer.php"})server.Get(path,[this](const auto&r,auto&res){page(r,res);});
  auto webDir=fs::path(cfg.value("web_index",std::string("web/index.html"))).parent_path();
  for(auto folder:{"assets","native"})if(fs::is_directory(webDir/folder))server.set_mount_point(std::string("/")+folder,(webDir/folder).string());
  server.Get("/api/server-info",[this](const httplib::Request&r,httplib::Response&res){if(!lan(r.remote_addr)){res.status=403;return;}reply(res,{{"ws_port",cfg.value("ws_port",8081)}});});
  auto handler=[this](const httplib::Request&r,httplib::Response&res){try{std::lock_guard l(mutex);check(lan(r.remote_addr),"LAN only",403);if(r.path=="/api/site-sync.php"){siteSync(r,res);return;}else if(r.path=="/api/mobile.php"){check(r.method=="GET","Method not allowed",405);reply(res,catalog(r));}else if(r.path=="/api/group-lesson.php"){reply(res,lesson(r));}else if(r.path=="/api/classroom-voice.php"){voice(r,res);}else if(r.path=="/api/education.php"){reply(res,education(r));}else{auto a=r.get_param_value("action");bool student=r.path=="/api/student.php";if(a=="local"&&student&&r.method=="POST"){reply(res,enroll(r,J::parse(r.body),res));return;}if(a=="login"&&r.method=="POST"){auto in=J::parse(r.body);auto u=db.one("SELECT * FROM users WHERE username=?",{str(in.at("username"))});auto pw=str(in.at("password"));check(!pw.empty()&&pw.size()<=1024&&!u.is_null()&&u["active"]==1&&u["role"]==(student?J("student"):in.at("role")),"Неверный логин или пароль",401);auto h=str(u["password_hash"]);
#ifdef _WIN32
      check(h.size()==60 && (h.rfind("$2y$",0)==0 || h.rfind("$2b$",0)==0 || h.rfind("$2a$",0)==0) && bcrypt_checkpw(pw.c_str(),h.c_str())==0,"Неверный логин или пароль",401);
#else
      crypt_data cd{};const char* result=crypt_r(pw.c_str(),h.c_str(),&cd);check(result&&h==result,"Неверный логин или пароль",401);
#endif
      reply(res,issue(u,res,student));return;}auto u=auth(r);if(a=="logout"&&r.method=="POST"){if(!student)csrf(r,u);db.query("DELETE FROM native_sessions WHERE token_hash=?",{hash(credential(r))});res.set_header("Set-Cookie","MINIVR=; Max-Age=0; Path=/; HttpOnly; SameSite=Strict");reply(res,{{"ok",true}});}else if(r.method=="GET"&&(a.empty()||a=="groups"||a=="session"))reply(res,{{"name",u["display_name"]},{"role",u["role"]},{"groups",groups(u)},{"csrf",u["csrf"]}});else throw Error(405,"Method not allowed");}}catch(const Error&e){reply(res,{{"error",e.what()},{"code",e.status==401?"session_invalid":"request_failed"}},e.status);}catch(const J::exception&){reply(res,{{"error","Invalid JSON or parameters"}},400);}catch(const std::exception&e){std::cerr<<e.what()<<'\n';reply(res,{{"error","Server error"}},500);}};
  for(auto path:{"/api/mobile.php","/api/student.php","/api/desktop-session.php","/api/group-lesson.php","/api/classroom-voice.php","/api/education.php","/api/site-sync.php"}){server.Get(path,handler);server.Post(path,handler);}
  // Serve media explicitly instead of relying on cpp-httplib mount points.
  // This is reliable with Windows drive paths and nested tile directories.
  server.Get(R"(/(uploads|tiles)/(.+))",[this](const httplib::Request&r,httplib::Response&res){
   std::cerr<<"[MEDIA] request "<<r.path<<std::endl;
   try{
    const auto folder=r.matches[1].str();
    const auto relative=fs::path(r.matches[2].str());
    check(!relative.empty()&&!relative.is_absolute(), "Invalid media path",400);
    for(const auto&part:relative)check(part!=".."&&part!=".", "Invalid media path",400);
    const auto base=fs::canonical(root/folder);
    const auto candidate=(base/relative).lexically_normal();
    const auto relLex=fs::relative(candidate,base);
    check(!relLex.empty()&&!relLex.is_absolute()&&*relLex.begin()!="..","Invalid media path",403);
    // Missing media is a normal 404; canonical() throws for nonexistent paths.
    if(!fs::exists(candidate)||!fs::is_regular_file(candidate)){
      std::cerr<<"[MEDIA] missing file: "<<candidate.string()<<std::endl;
      res.status=404;
      res.set_content("Media file not found","text/plain; charset=utf-8");
      return;
    }
    const auto file=fs::canonical(candidate);
    std::cerr<<"[MEDIA] resolved "<<file.string()<<std::endl;
    const auto rel=fs::relative(file,base);
    check(!rel.empty()&&!rel.is_absolute()&&*rel.begin()!="..","Invalid media path",403);
    auto ext=file.extension().string();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
    std::string mime="application/octet-stream";
    if(ext==".webp")mime="image/webp";else if(ext==".jpg"||ext==".jpeg")mime="image/jpeg";else if(ext==".png")mime="image/png";else if(ext==".glb")mime="model/gltf-binary";else if(ext==".gltf")mime="model/gltf+json";else if(ext==".mp3")mime="audio/mpeg";else if(ext==".m4a")mime="audio/mp4";else if(ext==".ogg")mime="audio/ogg";else if(ext==".wav")mime="audio/wav";else if(ext==".mp4")mime="video/mp4";
    res.set_header("Cache-Control","public, max-age=3600");
    res.set_header("X-Content-Type-Options","nosniff");
    res.set_content(read(file),mime.c_str());
   }catch(const Error&e){res.status=e.status;res.set_content(e.what(),"text/plain; charset=utf-8");}
    catch(const std::exception&e){std::cerr<<e.what()<<'\n';res.status=404;res.set_content("Media file not found","text/plain; charset=utf-8");}
  });
  server.set_file_extension_and_mimetype_mapping("webp","image/webp");server.set_file_extension_and_mimetype_mapping("glb","model/gltf-binary");server.set_file_extension_and_mimetype_mapping("gltf","model/gltf+json");server.set_file_extension_and_mimetype_mapping("m4a","audio/mp4");
  server.Get("/health",[](const auto&,auto&r){reply(r,{{"ok",true},{"server","minivr-native"}});});
 }
};
int main(int argc,char**argv){try{
 if(argc!=2){std::cerr<<"Usage: minivr-server config.json\n";return 2;}
 const fs::path configFile=fs::absolute(fs::path(argv[1])).lexically_normal();
 const fs::path base=configFile.parent_path();
 auto cfg=J::parse(read(configFile));
 check(cfg.is_object(),"Configuration must be a JSON object");
 const std::pair<const char*,const char*> defaults[]={{"database","data/minivr.sqlite"},{"schema","schema.sql"},{"media_root","public"},{"voice_dir","data/voice"},{"web_index","web/index.html"}};
 for(const auto&entry:defaults)if(!cfg.contains(entry.first)||!cfg[entry.first].is_string()||str(cfg[entry.first]).empty())cfg[entry.first]=entry.second;
 for(const auto&entry:defaults){fs::path p=cfg.at(entry.first).get<std::string>();if(p.is_relative())p=base/p;cfg[entry.first]=fs::absolute(p).lexically_normal().string();}
 cfg["_app_dir"]=base.string();
 fs::create_directories(fs::path(cfg.at("database").get<std::string>()).parent_path());
 const fs::path mediaRoot=cfg.at("media_root").get<std::string>();
 fs::create_directories(mediaRoot/"uploads");fs::create_directories(mediaRoot/"tiles");
 fs::create_directories(cfg.at("voice_dir").get<std::string>());
 App app(cfg);httplib::Server server;
 server.new_task_queue=[n=std::clamp(cfg.value("threads",8),2,32)]{return new httplib::ThreadPool(n);};
 server.set_payload_max_length(1048576);server.set_read_timeout(10,0);server.set_write_timeout(30,0);app.setup(server);
 int wsPort=cfg.value("ws_port",8081);std::unique_ptr<live::Server> liveServer;
 if(wsPort>0&&wsPort<=65535)liveServer=std::make_unique<live::Server>(cfg.value("bind",std::string("127.0.0.1")),wsPort,[&app](auto ip,auto target,auto cookie){return app.liveSnapshot(ip,target,cookie);});
 std::cerr<<"[START] config="<<configFile.string()<<std::endl;
 std::cerr<<"[START] data_root="<<base.string()<<std::endl;
 std::cerr<<"[START] media_root="<<fs::canonical(mediaRoot).string()<<std::endl;
 for(const auto&name:{"uploads","tiles"}){auto p=mediaRoot/name;std::cerr<<"[START] "<<name<<" exists="<<fs::is_directory(p)<<" path="<<fs::absolute(p).string()<<std::endl;}
 std::cout<<"MiniVR native server listening\n";
 const auto bindAddress=cfg.value("bind",std::string("127.0.0.1"));
 return server.listen(bindAddress.c_str(),cfg.value("port",8080))?0:1;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
,b+1);
  if(a==std::string::npos||b==std::string::npos||c==std::string::npos)return false;
  int iterations=0;try{size_t used=0;iterations=std::stoi(encoded.substr(a+1,b-a-1),&used);if(used!=b-a-1)return false;}catch(...){return false;}
  if(iterations<100000||iterations>2000000)return false;
  std::vector<unsigned char> salt,expected;if(!unhex(encoded.substr(b+1,c-b-1),salt)||!unhex(encoded.substr(c+1),expected)||salt.size()<16||salt.size()>32||expected.size()!=32)return false;
  std::vector<unsigned char> actual(expected.size());
  if(PKCS5_PBKDF2_HMAC(password.data(),static_cast<int>(password.size()),salt.data(),static_cast<int>(salt.size()),iterations,EVP_sha256(),static_cast<int>(actual.size()),actual.data())!=1)return false;
  return CRYPTO_memcmp(actual.data(),expected.data(),expected.size())==0;
 }
#ifdef _WIN32
 return encoded.size()==60&&(encoded.rfind("$2y$",0)==0||encoded.rfind("$2b$",0)==0||encoded.rfind("$2a$",0)==0)&&bcrypt_checkpw(password.c_str(),encoded.c_str())==0;
#else
 crypt_data cd{};const char* result=crypt_r(password.c_str(),encoded.c_str(),&cd);return result&&encoded==result;
#endif
}
struct Error:std::runtime_error{int status;Error(int s,std::string m):runtime_error(std::move(m)),status(s){}};
static void check(bool ok,std::string msg="Invalid request",int status=400){if(!ok)throw Error(status,msg);}
static J parse(const std::string&s,J fallback){auto j=J::parse(s,nullptr,false);return j.is_discarded()?fallback:j;}
static std::string str(const J&j){return j.is_string()?j.get<std::string>():"";}
static I integer(const J&j){check(j.is_number_integer(),"Integer expected");return j.get<I>();}
static double num(const J&j){check(j.is_number(),"Number expected");double v=j.get<double>();check(std::isfinite(v));return v;}
static std::string read(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("Cannot read "+p.string());return {std::istreambuf_iterator<char>(f),{}};}
struct DB{
 sqlite3* p=nullptr;
 explicit DB(const std::string&name){if(sqlite3_open_v2(name.c_str(),&p,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_FULLMUTEX,nullptr)!=SQLITE_OK)throw std::runtime_error("Cannot open SQLite");sqlite3_busy_timeout(p,5000);exec("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;");}
 ~DB(){sqlite3_close(p);}
 void exec(const std::string&s){char*err=nullptr;if(sqlite3_exec(p,s.c_str(),nullptr,nullptr,&err)!=SQLITE_OK){std::string m=err?err:"SQLite error";sqlite3_free(err);throw std::runtime_error(m);}}
 J query(const std::string&s,J args=J::array()){
  sqlite3_stmt* raw=nullptr;if(sqlite3_prepare_v2(p,s.c_str(),-1,&raw,nullptr)!=SQLITE_OK)throw std::runtime_error(sqlite3_errmsg(p));
  std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)> q(raw,sqlite3_finalize);
  int i=0;for(const auto&a:args){++i;int rc;if(a.is_null())rc=sqlite3_bind_null(raw,i);else if(a.is_number_integer())rc=sqlite3_bind_int64(raw,i,a.get<I>());else if(a.is_number())rc=sqlite3_bind_double(raw,i,a.get<double>());else{auto v=a.is_string()?str(a):a.dump();rc=sqlite3_bind_text(raw,i,v.c_str(),int(v.size()),SQLITE_TRANSIENT);}if(rc!=SQLITE_OK)throw std::runtime_error("SQLite bind");}
  J out=J::array();int rc;while((rc=sqlite3_step(raw))==SQLITE_ROW){J row=J::object();for(int c=0;c<sqlite3_column_count(raw);c++){std::string k=sqlite3_column_name(raw,c);switch(sqlite3_column_type(raw,c)){case SQLITE_INTEGER:row[k]=sqlite3_column_int64(raw,c);break;case SQLITE_FLOAT:row[k]=sqlite3_column_double(raw,c);break;case SQLITE_NULL:row[k]=nullptr;break;default:row[k]=reinterpret_cast<const char*>(sqlite3_column_text(raw,c));}}out.push_back(row);}if(rc!=SQLITE_DONE)throw std::runtime_error(sqlite3_errmsg(p));return out;
 }
 J one(const std::string&s,J a=J::array()){auto r=query(s,a);return r.empty()?J(nullptr):r[0];}
 struct Tx{DB&d;bool done=false;explicit Tx(DB&x):d(x){d.exec("BEGIN IMMEDIATE");}void commit(){d.exec("COMMIT");done=true;}~Tx(){if(!done)try{d.exec("ROLLBACK");}catch(...){}}};
};
static bool lan(const std::string&ip){int a,b,c,d;char extra;if(sscanf(ip.c_str(),"%d.%d.%d.%d%c",&a,&b,&c,&d,&extra)!=4)return ip=="::1";return a==10||a==127||(a==192&&b==168)||(a==172&&b>=16&&b<=31);}
static std::string cookie(const httplib::Request&r,const std::string&name){auto s=r.get_header_value("Cookie");std::regex re("(?:^|; *)"+name+"=([a-f0-9]{64})(?:;|$)");std::smatch m;return std::regex_search(s,m,re)?m[1].str():"";}
static std::string credential(const httplib::Request&r){auto a=r.get_header_value("Authorization");if(a.empty())a=r.get_header_value("X-MiniVR-Authorization");if(a.starts_with("Bearer "))return a.substr(7);return cookie(r,"MINIVR");}
static void reply(httplib::Response&r,const J&j,int status=200){r.status=status;r.set_header("Cache-Control","no-store");r.set_content(j.dump(-1,' ',false,J::error_handler_t::replace),"application/json; charset=utf-8");}
static I param(const httplib::Request&r,const char*k){auto s=r.get_param_value(k);check(std::regex_match(s,std::regex("[1-9][0-9]{0,17}")),"Invalid ID");return std::stoll(s);}

static std::string html(std::string s){std::string o;for(char c:s){switch(c){case '&':o+="&amp;";break;case '<':o+="&lt;";break;case '>':o+="&gt;";break;case '"':o+="&quot;";break;case '\'':o+="&#39;";break;default:o+=c;}}return o;}
static std::string safeJson(const J&j){auto s=j.dump(-1,' ',false,J::error_handler_t::replace);std::string o;for(char c:s){if(c=='<')o+="\\u003c";else if(c=='>')o+="\\u003e";else if(c=='&')o+="\\u0026";else o+=c;}return o;}
static std::string renderTemplate(const std::string&s,const std::map<std::string,std::string>&v){static const std::regex token("@@([A-Z]+)@@");std::string out;size_t pos=0;for(std::sregex_iterator it(s.begin(),s.end(),token),end;it!=end;++it){out+=s.substr(pos,it->position()-pos);auto f=v.find((*it)[1].str());if(f!=v.end())out+=f->second;pos=it->position()+it->length();}return out+s.substr(pos);}

class App{
 DB db;std::mutex mutex;J cfg;fs::path root,voiceDir,appDir,syncDataDir,syncConfig,syncLog;std::mutex syncMutex;std::thread syncThread;bool syncRunning=false;int syncExitCode=-1;
 J auth(const httplib::Request&r){auto t=credential(r);check(std::regex_match(t,std::regex("[a-f0-9]{64}")),"Сессия недоступна",401);auto u=db.one("SELECT u.id,u.display_name,u.role,s.csrf FROM native_sessions s JOIN users u ON u.id=s.user_id WHERE s.token_hash=? AND s.expires>? AND u.active=1 AND u.session_version=s.session_version",{hash(t),now()});check(!u.is_null(),"Сессия недоступна",401);return u;}
 void csrf(const httplib::Request&r,const J&u){check(u["role"]=="teacher"&&r.get_header_value("X-CSRF-Token")==str(u["csrf"]),"Доступ запрещён",403);}
 J groups(const J&u){return u["role"]=="teacher"?db.query("SELECT id,name FROM teaching_groups WHERE owner_id=? ORDER BY name",{u["id"]}):db.query("SELECT g.id,g.name FROM teaching_groups g JOIN teaching_members m ON m.group_id=g.id WHERE m.student_id=? ORDER BY g.name",{u["id"]});}
 void access(I group,const J&u){auto g=u["role"]=="teacher"?db.one("SELECT id FROM teaching_groups WHERE id=? AND owner_id=?",{group,u["id"]}):db.one("SELECT group_id FROM teaching_members WHERE group_id=? AND student_id=?",{group,u["id"]});check(!g.is_null(),"Группа недоступна",403);}
 J issue(const J&u,httplib::Response&r,bool bearer){auto t=randomToken(),c=randomToken();db.query("DELETE FROM native_sessions WHERE expires<=?",{now()});db.query("INSERT INTO native_sessions VALUES(?,?,?,?,?)",{hash(t),u["id"],u["session_version"],c,now()+86400000LL*30});J out={{"role",u["role"]},{"name",u["display_name"]},{"groups",groups(u)},{"csrf",c}};if(bearer)out["token"]=t;else r.set_header("Set-Cookie","MINIVR="+t+"; Path=/; HttpOnly; SameSite=Strict");return out;}
 J enroll(const httplib::Request&r,const J&in,httplib::Response&res){check(cfg.value("local_students",false)&&lan(r.remote_addr),"Локальный режим отключён",403);auto device=str(in.value("device",J()));check(std::regex_match(device,std::regex("[a-f0-9]{64}")));I g=cfg.value("group_id",0LL);DB::Tx tx(db);check(!db.one("SELECT id FROM teaching_groups WHERE id=?",{g}).is_null(),"Группа не настроена");auto name="lan-"+hash(device).substr(0,60);auto u=db.one("SELECT * FROM users WHERE username=?",{name});if(u.is_null()){auto rows=db.query("SELECT display_name FROM users WHERE username LIKE 'lan-%'");check(rows.size()<size_t(cfg.value("max_students",100)),"Лимит учащихся");I n=1;for(auto&a:rows){std::smatch m;auto s=str(a["display_name"]);if(std::regex_match(s,m,std::regex("Ученик-([0-9]{1,9})")))n=std::max(n,std::stoll(m[1])+1);}db.query("INSERT INTO users(username,display_name,password_hash,role) VALUES(?,?,?,'student')",{name,"Ученик-"+std::to_string(n),"!"});u=db.one("SELECT * FROM users WHERE username=?",{name});}check(u["active"]==1&&u["role"]=="student","Устройство заблокировано",403);db.query("INSERT OR IGNORE INTO teaching_members VALUES(?,?)",{g,u["id"]});db.query("DELETE FROM native_sessions WHERE user_id=?",{u["id"]});auto out=issue(u,res,true);res.set_header("Set-Cookie","MINIVR="+str(out["token"])+"; Path=/; HttpOnly; SameSite=Strict");out["groups"]=db.query("SELECT id,name FROM teaching_groups WHERE id=?",{g});out["local"]=true;tx.commit();return out;}
 std::string media(std::string p){if(p.empty())return p;auto origin=std::string("https://vr.specdpo.ru");if(p.starts_with(origin+"/"))p.erase(0,origin.size());if(p.find("://")!=std::string::npos||p.starts_with("//"))return "";if(!p.starts_with("/"))p="/"+p;return p;}
 void field(J&v,const char*k){if(v.contains(k)&&v[k].is_string())v[k]=media(str(v[k]));}
 void assetFields(J&v){if(v.is_object()){for(auto it=v.begin();it!=v.end();++it){if(it->is_string()){auto s=str(*it);if(s.starts_with("/uploads/")||s.starts_with("/tiles/")||s.starts_with("https://vr.specdpo.ru/uploads/")||s.starts_with("https://vr.specdpo.ru/tiles/"))*it=media(s);}else if(it->is_structured())assetFields(*it);}}else if(v.is_array())for(auto&x:v)assetFields(x);}
 void scene(J&v,I id){field(v,"image");field(v,"preview");field(v,"scene_audio");for(auto k:{"effects","guided_points","camera_keyframes"})if(v.contains(k)){v[k]=parse(str(v[k]),std::string(k)=="effects"?J::object():J::array());assetFields(v[k]);}v["tiles_manifest"]=nullptr;auto image=str(v["image"]);auto stem=fs::path(image.substr(0,image.find('?'))).stem().string();if(v["projection"]=="360"&&v["stereo"]=="mono"&&std::regex_match(stem,std::regex("[a-zA-Z0-9_.-]+"))&&fs::is_regular_file(root/"tiles"/stem/"manifest.json"))v["tiles_manifest"]="/tiles/"+stem+"/manifest.json";auto objects=db.query("SELECT id,name,file_url AS url,format,settings,sort_order FROM panorama_3d_objects WHERE panorama_id=? ORDER BY sort_order,id",{id});v["objects"]=J::array();for(auto&o:objects){o["settings"]=parse(str(o["settings"]),J::object());if(o["settings"].is_object()&&o["settings"].value("visible",true)==false)continue;field(o,"url");assetFields(o["settings"]);v["objects"].push_back(o);}}
 J catalog(const httplib::Request&r){auto a=r.get_param_value("action");if(a.empty()||a=="catalog"){auto p=db.query("SELECT id,title,description,image,preview,projection,stereo FROM panoramas WHERE published=1 ORDER BY id DESC");auto categories=db.query("SELECT c.id,c.title,c.description,c.cover,c.sort_order,(SELECT COUNT(*) FROM tours t WHERE t.category_id=c.id AND t.published=1) tour_count FROM tour_categories c WHERE c.published=1 AND EXISTS(SELECT 1 FROM tours t WHERE t.category_id=c.id AND t.published=1) ORDER BY c.sort_order,c.title,c.id");auto t=db.query("SELECT t.id,t.title,t.description,t.category_id,c.title category_title,COALESCE(NULLIF(t.cover,''),(SELECT p.preview FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=t.id AND p.published=1 ORDER BY s.sort_order,s.id LIMIT 1),'') cover,(SELECT COUNT(*) FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=t.id AND p.published=1) scene_count FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL) ORDER BY t.id DESC");for(auto&v:p){field(v,"preview");field(v,"image");}for(auto&v:categories)field(v,"cover");for(auto&v:t)field(v,"cover");return {{"version",1},{"categories",categories},{"panoramas",p},{"tours",t}};}if(a=="music"){auto t=db.query("SELECT id,title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id");for(auto&v:t)field(v,"file_path");return {{"version",1},{"tracks",t}};}I id=param(r,"id");if(a=="panorama"){auto p=db.one("SELECT id,title,description,image,preview,projection,stereo,effects FROM panoramas WHERE id=? AND published=1",{id});check(!p.is_null(),"not_found",404);scene(p,id);return {{"version",1},{"panorama",p}};}check(a=="tour");auto t=db.one("SELECT t.id,t.title,t.description,t.cover,t.start_scene_id,t.category_id,c.title category_title FROM tours t LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.id=? AND t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL)",{id});check(!t.is_null(),"not_found",404);field(t,"cover");auto s=db.query("SELECT s.id,s.panorama_id,COALESCE(NULLIF(s.title,''),p.title) title,p.description,s.duration_seconds,s.guided_points,s.scene_audio,s.camera_keyframes,s.geo_lat,s.geo_lng,s.start_yaw,s.start_pitch,s.start_fov,p.image,p.preview,p.projection,p.stereo,p.effects FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id WHERE s.tour_id=? AND p.published=1 ORDER BY s.sort_order,s.id",{id});for(auto&v:s)scene(v,integer(v["panorama_id"]));auto h=db.query("SELECT h.*,target.panorama_id target_panorama_id FROM hotspots h JOIN tour_scenes s ON s.id=h.scene_id JOIN panoramas p ON p.id=s.panorama_id LEFT JOIN tour_scenes target ON target.id=h.target_scene_id WHERE s.tour_id=? AND p.published=1 ORDER BY h.id",{id});J filtered=J::array();for(auto&v:h){if(v["type"]=="scene"&&std::none_of(s.begin(),s.end(),[&](const J&x){return x["id"]==v["target_scene_id"];}))continue;if(v["type"]=="image"){field(v,"content");field(v,"depth_map");}filtered.push_back(v);}return {{"version",1},{"tour",t},{"scenes",s},{"hotspots",filtered}};}
 J state(I g,I time){auto row=db.one("SELECT state FROM group_lessons WHERE group_id=?",{g});if(row.is_null())return nullptr;J s=parse(str(row["state"]),nullptr);if(s.is_null())return s;
  if(!s.contains("test_mode")||!s.contains("has_final_quiz")){I tour=integer(s["tour"]);auto setting=db.one("SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?",{tour});if(!s.contains("test_mode"))s["test_mode"]=setting.is_null()?J("auto"):setting["launch_mode"];if(!s.contains("has_final_quiz"))s["has_final_quiz"]=integer(db.one("SELECT COUNT(*) n FROM edu_items WHERE tour_id=? AND scene_id=0 AND kind='quiz'",{tour})["n"])>0;}
  if(!s.contains("quiz_started"))s["quiz_started"]=false;
  if(!s.contains("pointer"))s["pointer"]=nullptr;
  if(s["pointer"].is_object()&&integer(s["pointer"].value("expires",J(0)))<=time)s["pointer"]=nullptr;
  if(s["status"]=="running")while(integer(s["deadline"])>0&&time>=integer(s["deadline"])){I i=integer(s["index"])+1;s["view"]=nullptr;s["pointer"]=nullptr;if(i>=I(s["scenes"].size())){s["status"]="finished";s["deadline"]=0;break;}s["index"]=i;I d=integer(s["scenes"][i]["duration"])*1000;s["deadline"]=d?integer(s["deadline"])+d:0;}
  return s;}
 I duration(const J&v){I n=integer(v);check(n>=0&&n<=3600);return n;}
 J command(I g,J s,const J&in,I time){auto a=str(in.value("action",J()));if(a=="assign"){I t=integer(in.at("tour"));auto scenes=db.query("SELECT s.id,s.panorama_id,COALESCE(s.title,p.title) title,COALESCE(s.duration_seconds,30) duration FROM tour_scenes s JOIN panoramas p ON p.id=s.panorama_id JOIN tours t ON t.id=s.tour_id LEFT JOIN tour_categories c ON c.id=t.category_id AND c.published=1 WHERE t.id=? AND t.published=1 AND (t.category_id IS NULL OR c.id IS NOT NULL) AND p.published=1 ORDER BY s.sort_order,s.id",{t});check(!scenes.empty(),"Экскурсия недоступна");for(auto&v:scenes)duration(v["duration"]);s={{"tour",t},{"scenes",scenes},{"index",0},{"status","ready"},{"deadline",0},{"remaining",0},{"audio",true},{"hide",false},{"cardboard",false},{"view",nullptr},{"pointer",nullptr},{"revision",0},{"lesson",randomToken(12)},{"quiz_started",false}};
   auto setting=db.one("SELECT launch_mode FROM edu_tour_settings WHERE tour_id=?",{t});
   s["test_mode"]=setting.is_null()?J("auto"):setting["launch_mode"];
   s["has_final_quiz"]=integer(db.one("SELECT COUNT(*) n FROM edu_items WHERE tour_id=? AND scene_id=0 AND kind='quiz'",{t})["n"])>0;}else{check(!s.is_null()&&in.value("lesson",J())==s["lesson"],"Экскурсия изменилась");I i=integer(s["index"]);auto d=[&]{return duration(s["scenes"][integer(s["index"])]["duration"])*1000;};if(a=="start"){if(s["status"]=="finished"){s["index"]=0;s["quiz_started"]=false;}if(s["status"]!="running"){I n=s["status"]=="paused"?integer(s["remaining"]):d();s["deadline"]=n?time+n:0;s["status"]="running";}}else if(a=="pause"){if(s["status"]=="running"){s["remaining"]=std::max(0LL,integer(s["deadline"])-time);s["deadline"]=0;s["status"]="paused";}}else if(a=="stop"){s["status"]="ready";s["index"]=0;s["deadline"]=0;s["remaining"]=0;s["view"]=nullptr;s["quiz_started"]=false;}else if(a=="scene"){I n=integer(in.at("index"));check(n>=0&&n<I(s["scenes"].size()));s["index"]=n;s["view"]=nullptr;if(s["status"]=="finished")s["status"]="ready";s["remaining"]=d();s["deadline"]=s["status"]=="running"&&d()?time+d():0;}else if(a=="durations"){auto v=in.at("durations");check(v.is_array()&&v.size()==s["scenes"].size());I old=d();for(size_t k=0;k<v.size();k++)s["scenes"][k]["duration"]=duration(v[k]);if(old!=d()){s["remaining"]=d();s["deadline"]=s["status"]=="running"&&d()?time+d():0;}}else if(a=="audio"||a=="hide"||a=="cardboard"){check(in.at("value").is_boolean());s[a]=in["value"];}else if(a=="release"){s["view"]=nullptr;}
 else if(a=="quiz-start"){check(s.value("has_final_quiz",false)&&(s["status"]=="running"||s["status"]=="paused"||s["status"]=="finished")&&s.value("test_mode",std::string("auto"))=="manual","Итоговый тест недоступен");s["status"]="finished";s["deadline"]=0;s["remaining"]=0;s["view"]=nullptr;s["quiz_started"]=true;}
 else if(a=="pointer"){check(in.at("scene")==s["scenes"][i]["id"]);if(in.value("enabled",false)){s["pointer"]={{"scene",in["scene"]},{"yaw",std::fmod(num(in.at("yaw")),360.)},{"pitch",std::clamp(num(in.at("pitch")),-90.,90.)},{"expires",time+1800}};}else s["pointer"]=nullptr;}
 else if(a=="view"){check(in.at("scene")==s["scenes"][i]["id"]);s["view"]={{"yaw",std::fmod(num(in.at("yaw")),360.)},{"pitch",std::clamp(num(in.at("pitch")),-85.,85.)},{"fov",std::clamp(num(in.at("fov")),30.,95.)},{"stamp",randomToken(8)}};}else if(a=="ink"||a=="ink-undo"||a=="ink-clear"){check(in.at("scene")==s["scenes"][i]["id"]);auto key=std::to_string(integer(in["scene"]));if(!s.contains("ink")||!s["ink"].is_object())s["ink"]=J::object();auto& strokes=s["ink"][key];if(!strokes.is_array())strokes=J::array();if(a=="ink-clear")strokes=J::array();else if(a=="ink-undo"){if(!strokes.empty())strokes.erase(strokes.end()-1);}else{auto v=in.at("stroke");check(std::regex_match(str(v.at("color")),std::regex("#[a-fA-F0-9]{6}")));double w=num(v.at("width"));check(w>=.1&&w<=3);auto p=v.at("points");check(p.is_array()&&!p.empty()&&p.size()<=400&&strokes.size()<150);size_t total=p.size();for(auto&list:s["ink"])for(auto&stroke:list)total+=stroke["points"].size();check(total<=12000);for(auto&pt:p){check(pt.is_array()&&pt.size()==2);check(std::abs(num(pt[0]))<=360&&std::abs(num(pt[1]))<=90);}strokes.push_back(v);}}else throw Error(400,"Неизвестная команда");}s["revision"]=integer(s["revision"])+1;db.query("INSERT INTO group_lessons VALUES(?,?) ON CONFLICT(group_id) DO UPDATE SET state=excluded.state",{g,s.dump()});return s;}
 bool active(const J&s){return !s.is_null()&&(s["status"]=="running"||s["status"]=="paused");}
 J lesson(const httplib::Request&r){auto u=auth(r);I g=param(r,"group"),t=now();access(g,u);auto s=state(g,t);if(r.method=="POST"){csrf(r,u);check(u["role"]=="teacher","Доступ запрещён",403);DB::Tx tx(db);s=command(g,s,J::parse(r.body),t);tx.commit();}else if(u["role"]=="student")db.query("INSERT INTO classroom_presence VALUES(?,?,?) ON CONFLICT(group_id,student_id) DO UPDATE SET last_seen=excluded.last_seen WHERE last_seen<=excluded.last_seen-5000",{g,u["id"],t});J out={{"state",s},{"now",t},{"voice",active(s)?db.query("SELECT id,created FROM classroom_voice WHERE group_id=? AND lesson=? AND created>=? ORDER BY id",{g,s["lesson"],t-600000}):J::array()}};if(u["role"]=="teacher"){auto m=db.query("SELECT u.id,u.display_name,p.last_seen FROM teaching_members m JOIN users u ON u.id=m.student_id LEFT JOIN classroom_presence p ON p.group_id=m.group_id AND p.student_id=m.student_id WHERE m.group_id=? AND u.role='student' ORDER BY u.display_name",{g});for(auto&v:m)v["online"]=!v["last_seen"].is_null()&&t-integer(v["last_seen"])<=20000;out["members"]=m;}return out;}
 J education(const httplib::Request&r){
  auto u=auth(r);I tour=param(r,"tour"),g=r.has_param("group")?param(r,"group"):0,t=now();
  J s=nullptr;if(g){access(g,u);s=state(g,t);check(!s.is_null()&&integer(s["tour"])==tour,"Экскурсия изменилась",409);}
  auto action=r.get_param_value("action");if(action.empty())action="items";
  if(r.method=="POST")check(r.get_header_value("X-CSRF-Token")==str(u["csrf"]),"Неверный токен",403);
  if(action=="gaze"&&r.method=="POST"){
   check(g>0&&u["role"]=="student"&&active(s),"Только ученик активного занятия",403);
   auto in=J::parse(r.body);check(in.is_object()&&in.value("lesson",J())==s["lesson"]&&integer(in.value("scene",J(0)))==integer(s["scenes"][integer(s["index"])]["id"]),"Занятие изменилось",409);
   double yaw=num(in.at("yaw")),pitch=num(in.at("pitch"));check(yaw>=-180&&yaw<=180&&pitch>=-90&&pitch<=90,"Неверные координаты");
   db.query("INSERT INTO edu_gaze(group_id,student_id,lesson,scene_id,yaw,pitch,seen) VALUES(?,?,?,?,?,?,?) ON CONFLICT(group_id,student_id) DO UPDATE SET lesson=excluded.lesson,scene_id=excluded.scene_id,yaw=excluded.yaw,pitch=excluded.pitch,seen=excluded.seen",{g,u["id"],s["lesson"],in["scene"],yaw,pitch,t});
   return {{"ok",true}};
  }
  if(action=="gaze"&&r.method=="GET"){
   check(g>0&&u["role"]=="teacher","Только преподаватель",403);
   return {{"members",db.query("SELECT u.display_name,g.yaw,g.pitch FROM edu_gaze g JOIN teaching_members m ON m.group_id=g.group_id AND m.student_id=g.student_id JOIN users u ON u.id=g.student_id WHERE g.group_id=? AND g.lesson=? AND g.scene_id=? AND g.seen>=?",{g,s["lesson"],s["scenes"][integer(s["index"])]["id"],t-5000})}};
  }
  if(action=="items"&&r.method=="GET"){
   if(g)check((s["status"]=="running"||s["status"]=="paused")||(s["status"]=="finished"&&(s.value("test_mode",std::string("auto"))=="auto"||s.value("quiz_started",false))),"Тест пока недоступен",403);
   auto rows=db.query("SELECT id,scene_id,kind,body FROM edu_items WHERE tour_id=? ORDER BY id",{tour});J items=J::array();
   for(auto&v:rows){J b=parse(str(v["body"]),J::object());if(!b.is_object())continue;if(str(v["kind"])=="quiz")b.erase("answer");J item={{"id",v["id"]},{"scene_id",v["scene_id"]},{"kind",v["kind"]}};item.update(b);items.push_back(std::move(item));}
   return {{"items",items},{"csrf",u["csrf"]},{"student",u["role"]=="student"},{"lesson",s.is_null()?std::string():str(s["lesson"])}};
  }
  if(action=="report"&&r.method=="GET"){
   check(g>0&&u["role"]=="teacher","Только преподаватель",403);
   check(!s.is_null()&&integer(s["tour"])==tour,"Занятие не найдено",404);
   auto rows=db.query(
    "SELECT u.id student_id,u.display_name,"
    "COUNT(DISTINCT e.id) total,"
    "COUNT(DISTINCT a.item_id) answered,"
    "COALESCE(SUM(CASE WHEN a.correct=1 THEN 1 ELSE 0 END),0) correct,"
    "COALESCE(SUM(a.points),0) points "
    "FROM teaching_members m JOIN users u ON u.id=m.student_id "
    "LEFT JOIN edu_items e ON e.tour_id=? AND e.scene_id=0 AND e.kind='quiz' "
    "LEFT JOIN (SELECT item_id,student_id,group_id,tour_id,lesson,MAX(correct) correct,MAX(points) points "
    "FROM edu_attempts WHERE group_id=? AND tour_id=? AND lesson=? "
    "GROUP BY item_id,student_id,group_id,tour_id,lesson) a "
    "ON a.item_id=e.id AND a.student_id=u.id AND a.group_id=m.group_id "
    "WHERE m.group_id=? AND u.role='student' "
    "GROUP BY u.id,u.display_name ORDER BY u.display_name",
    {tour,g,tour,str(s["lesson"]),g});
   return {{"lesson",s["lesson"]},{"tour",tour},{"status",s["status"]},{"rows",rows}};
  }
  if(action=="answer"&&r.method=="POST"){
   check(g>0&&u["role"]=="student","Только ученик может отвечать",403);
   auto in=J::parse(r.body);check(in.is_object()&&in.value("lesson",J())==s["lesson"],"Занятие изменилось",409);
   I item=integer(in.at("item"));auto row=db.one("SELECT id,scene_id,kind,body FROM edu_items WHERE id=? AND tour_id=?",{item,tour});check(!row.is_null(),"Задание не найдено",404);
   I scene=integer(row["scene_id"]);std::string kind=str(row["kind"]);J b=parse(str(row["body"]),J::object());bool final=scene==0;
   if(final)check(s["status"]=="finished"&&(s.value("test_mode",std::string("auto"))=="auto"||s.value("quiz_started",false))&&kind=="quiz","Итоговый тест не запущен",403);
   else check(active(s)&&scene==integer(s["scenes"][integer(s["index"])]["id"]),"Задание не относится к текущей панораме",409);
   bool correct=false;
   if(kind=="quiz"){I answer=integer(in.at("answer"));check(b.contains("options")&&answer>=0&&answer<I(b["options"].size()),"Неверный ответ");correct=answer==integer(b["answer"]);}
   else if(kind=="find"){
    double yaw=num(in.at("yaw")),pitch=num(in.at("pitch"));check(yaw>=-180&&yaw<=180&&pitch>=-90&&pitch<=90,"Неверные координаты");
    if(b.contains("polygon")&&b["polygon"].is_array()&&b["polygon"].size()>=3){
     auto wrap=[](double x){return std::fmod(std::fmod(x+180.,360.)+360.,360.)-180.;};
     std::vector<std::pair<double,double>> pts;double prev=num(b["polygon"][0][0]);for(auto&p:b["polygon"]){double x=prev+wrap(num(p[0])-prev);pts.emplace_back(x,num(p[1]));prev=x;}
     double center=0;for(auto&p:pts)center+=p.first;center/=pts.size();double x=center+wrap(yaw-center);bool inside=false;
     for(size_t a=0,z=pts.size()-1;a<pts.size();z=a++){auto [ax,ay]=pts[z];auto [bx,by]=pts[a];if((ay>pitch)!=(by>pitch)&&x<(bx-ax)*(pitch-ay)/(by-ay)+ax)inside=!inside;}correct=inside;
    }else{
     constexpr double rad=3.14159265358979323846/180.;double y=yaw*rad,p=pitch*rad,ty=num(b.at("yaw"))*rad,tp=num(b.at("pitch"))*rad;
     double dot=std::sin(tp)*std::sin(p)+std::cos(tp)*std::cos(p)*std::cos(y-ty);double distance=std::acos(std::clamp(dot,-1.,1.))/rad;correct=distance<=num(b.value("radius",J(8)));
    }
   }else throw Error(400,"Это задание не требует ответа");
   I points=correct?integer(b.value("points",J(1))):0;
   db.query("INSERT INTO edu_attempts(item_id,student_id,group_id,tour_id,lesson,correct,points,created_at) VALUES(?,?,?,?,?,?,?,?)",{item,u["id"],g,tour,s["lesson"],correct?1:0,points,t});
   return {{"correct",correct},{"points",points}};
  }
  throw Error(405,"Неизвестная операция");
 }
 void voice(const httplib::Request&r,httplib::Response&res){auto u=auth(r);I g=param(r,"group"),t=now();access(g,u);auto s=state(g,t);check(active(s),"Нет активной экскурсии",404);if(r.method=="POST"){csrf(r,u);check(r.get_param_value("lesson")==str(s["lesson"]));auto&b=r.body;check(b.size()>=12&&b.size()<=1048576);std::string mime;if(b.starts_with("OggS"))mime="audio/ogg";else if(b.substr(4,4)=="ftyp")mime="audio/mp4";else if(b.substr(0,4)==std::string("\x1a\x45\xdf\xa3",4))mime="audio/webm";else throw Error(400,"Неверный формат");auto recent=db.one("SELECT COUNT(*) n,MAX(created) last FROM classroom_voice WHERE group_id=? AND created>=?",{g,t-600000});check(integer(recent["n"])<60&&(recent["last"].is_null()||t-integer(recent["last"])>=1500),"Слишком частая отправка",429);for(auto&old:db.query("SELECT token FROM classroom_voice WHERE created<? LIMIT 100",{t-600000})){auto token=str(old["token"]);if(std::regex_match(token,std::regex("[a-f0-9]{48}")))fs::remove(voiceDir/token);}db.query("DELETE FROM classroom_voice WHERE created<?",{t-600000});auto token=randomToken(24);std::ofstream f(voiceDir/token,std::ios::binary);f.write(b.data(),b.size());f.close();check(bool(f),"Ошибка записи",500);try{db.query("INSERT INTO classroom_voice(group_id,lesson,token,mime,created) VALUES(?,?,?,?,?)",{g,s["lesson"],token,mime,t});}catch(...){fs::remove(voiceDir/token);throw;}reply(res,{{"id",sqlite3_last_insert_rowid(db.p)}});}else{auto v=db.one("SELECT token,mime FROM classroom_voice WHERE id=? AND group_id=? AND lesson=? AND created>=?",{param(r,"id"),g,s["lesson"],t-600000});check(!v.is_null(),"not_found",404);auto token=str(v["token"]);check(std::regex_match(token,std::regex("[a-f0-9]{48}")),"not_found",404);res.set_header("Cache-Control","no-store");res.set_content(read(voiceDir/token),str(v["mime"]).c_str());}}
 J musicTracks(){auto t=db.query("SELECT id,title,artist,file_path FROM music_tracks WHERE is_active=1 ORDER BY sort_order,id");for(auto&v:t)field(v,"file_path");return t;}
 fs::path syncScript()const{
  std::vector<fs::path> candidates={appDir/"scripts"/"sync_site_apply_windows.py",appDir.parent_path()/"scripts"/"sync_site_apply_windows.py",appDir.parent_path().parent_path()/"server-native"/"scripts"/"sync_site_apply_windows.py"};
  for(const auto&p:candidates)if(fs::is_regular_file(p))return fs::canonical(p);
  return {};
 }
 static std::string quoteCommandPath(const fs::path&p){return "\""+fs::absolute(p).string()+"\"";}
 void siteSync(const httplib::Request&r,httplib::Response&res){
  auto u=auth(r);check(u["role"]=="teacher","Только преподаватель может запускать синхронизацию",403);
  auto action=r.get_param_value("action");
  if(r.method=="GET"&&action=="status"){
   std::lock_guard guard(syncMutex);std::string logText;
   if(fs::is_regular_file(syncLog)){std::ifstream f(syncLog,std::ios::binary);if(f){f.seekg(0,std::ios::end);auto n=static_cast<std::streamoff>(f.tellg());if(n>65536)f.seekg(n-std::streamoff(65536),std::ios::beg);else f.seekg(0);logText.assign(std::istreambuf_iterator<char>(f),{});}}
   std::string savedSite="https://vr.specdpo.ru";if(fs::is_regular_file(syncConfig)){auto saved=parse(read(syncConfig),J::object());savedSite=str(saved.value("site",J(savedSite)));}reply(res,{{"configured",fs::is_regular_file(syncConfig)},{"site",savedSite},{"running",syncRunning},{"exit_code",syncExitCode<0?J(nullptr):J(syncExitCode)},{"log",logText}});return;
  }
  check(r.method=="POST"&&action=="start","Method not allowed",405);csrf(r,u);
  J in=parse(r.body,J::object());check(in.is_object(),"Invalid request");
  std::string site=in.value("site",std::string("https://vr.specdpo.ru"));while(!site.empty()&&site.back()=='/')site.pop_back();
  std::string token=in.value("token",std::string());
  if(token.empty()&&fs::is_regular_file(syncConfig)){auto saved=parse(read(syncConfig),J::object());token=str(saved.value("token",J()));}
  check(std::regex_match(site,std::regex("https://[A-Za-z0-9.-]+(:[0-9]{1,5})?")),"Укажите HTTPS-адрес сайта без пути");
  check(std::regex_match(token,std::regex("[a-f0-9]{64}")),"Введите токен синхронизации с сайта");
  auto script=syncScript();check(!script.empty(),"Не найден scripts/sync_site_apply_windows.py. Обновите папку server-native/scripts.",500);
  fs::create_directories(syncDataDir);
  auto configTmp=syncConfig;configTmp+=".tmp";
  {std::ofstream f(configTmp,std::ios::binary|std::ios::trunc);check(bool(f),"Не удалось сохранить настройки синхронизации",500);f<<J{{"site",site},{"token",token},{"database",cfg.value("database",std::string("data/minivr.sqlite"))},{"media_root",cfg.value("media_root",std::string("public"))}}.dump(2);f.close();check(bool(f),"Не удалось сохранить настройки синхронизации",500);}
  std::error_code ec;fs::rename(configTmp,syncConfig,ec);if(ec){fs::remove(syncConfig,ec);ec.clear();fs::rename(configTmp,syncConfig,ec);}check(!ec,"Не удалось заменить настройки синхронизации",500);std::error_code permError;fs::permissions(syncConfig,fs::perms::owner_read|fs::perms::owner_write,fs::perm_options::replace,permError);
  auto schema=fs::path(cfg.value("schema",std::string("schema.sql")));if(schema.is_relative())schema=appDir/schema;
  std::string command;
#ifdef _WIN32
  command=(std::system("where py >nul 2>nul")==0?"py -3 ":"python ");
#else
  command="python3 ";
#endif
  command+=quoteCommandPath(script)+" --config "+quoteCommandPath(syncConfig)+" --root "+quoteCommandPath(appDir)+" --schema "+quoteCommandPath(schema)+" --delay 20 > "+quoteCommandPath(syncLog)+" 2>&1";
  {
   std::lock_guard guard(syncMutex);check(!syncRunning,"Синхронизация уже выполняется",409);
   if(syncThread.joinable())syncThread.join();
   syncExitCode=-1;syncRunning=true;
   syncThread=std::thread([this,command](){int code=std::system(command.c_str());std::lock_guard done(syncMutex);syncExitCode=code;syncRunning=false;std::ofstream f(syncLog,std::ios::binary|std::ios::app);if(f)f<<"\n[SYNC_EXIT_CODE] "<<code<<"\n";});
  }
  reply(res,{{"ok",true},{"running",true},{"site",site}});
 }
 void page(const httplib::Request&r,httplib::Response&res){
  try{std::lock_guard l(mutex);check(lan(r.remote_addr),"LAN only",403);
   auto index=fs::path(cfg.value("web_index",std::string("web/index.html")));auto dir=index.parent_path();
   std::map<std::string,std::string> v{{"TRACKS",safeJson(musicTracks())}};std::string file="index.html";
   if(r.path=="/classroom"||r.path=="/classroom.php"||r.path=="/login"||r.path=="/login.php")file="classroom.html";else if(r.path=="/student"||r.path=="/student.php")file="student.html";
   else if(r.path=="/tour"||r.path=="/tour.php"||r.path=="/viewer"||r.path=="/viewer.php"){
    bool isTour=r.path.starts_with("/tour");I id=param(r,"id");I tid=isTour?id:(r.has_param("tour")?param(r,"tour"):0);J data,p,hot=J::array(),scenes=J::array();I sid=0,idx=-1;
    if(tid){httplib::Request q;q.params.emplace("action","tour");q.params.emplace("id",std::to_string(tid));data=catalog(q);scenes=data["scenes"];check(!scenes.empty(),"Экскурсия пуста",404);}
    if(isTour){file="tour.html";auto t=data["tour"];auto first=scenes[0];for(auto&s:scenes)if(s["id"]==t["start_scene_id"])first=s;v["TITLE"]=html(str(t["title"]));auto categoryTitle=str(t["category_title"]);v["CATEGORY"]=html(categoryTitle.empty()?"ВИРТУАЛЬНАЯ ЭКСКУРСИЯ":categoryTitle);v["DESCRIPTION"]=html(str(t["description"]));v["START"]="/viewer.php?id="+first["panorama_id"].dump()+"&amp;tour="+std::to_string(tid)+"&amp;scene="+first["id"].dump();v["TOURJSON"]=safeJson(data);}
    else{file="viewer.html";if(tid){sid=param(r,"scene");for(size_t i=0;i<scenes.size();i++)if(scenes[i]["id"]==sid&&scenes[i]["panorama_id"]==id){p=scenes[i];idx=I(i);break;}check(idx>=0,"Панорама недоступна",404);for(auto&h:data["hotspots"])if(h["scene_id"]==sid)hot.push_back(h);}
     else{httplib::Request q;q.params.emplace("action","panorama");q.params.emplace("id",std::to_string(id));p=catalog(q)["panorama"];}
     J objects=J::array();for(auto&o:p["objects"]){J s=o["settings"].is_object()?o["settings"]:J::object();for(auto k:{"id","name","url","format"})s[k]=o[k];objects.push_back(s);}
     for(auto& s:scenes){if(s["effects"].is_object())s["effects"]=s["effects"].dump();}
     for(auto k:{"title","image","projection","stereo"}){std::string upper=k;for(auto&c:upper)c=char(std::toupper(static_cast<unsigned char>(c)));v[upper]=html(str(p[k]));}
     v["CLASSROOM"]=r.has_param("classroom")&&r.get_param_value("classroom")!="0"?"1":"0";v["BACK"]=tid?"/tour.php?id="+std::to_string(tid):"/";v["TOUR"]=std::to_string(tid);v["SCENE"]=std::to_string(sid);v["TILES"]=html(str(p["tiles_manifest"]));v["EFFECTS"]=html(p["effects"].dump());v["OBJECTS"]=html(objects.dump());v["MUSIC"]=p["effects"].is_object()&&p["effects"].contains("musicTrackId")&&p["effects"]["musicTrackId"].is_number_integer()?p["effects"]["musicTrackId"].dump():"0";v["TOURDATA"]=safeJson(J{{"scenes",scenes},{"current",idx},{"title",p["title"]},{"description",p["description"]}});v["HOTSPOTS"]=safeJson(hot);
    }
   }
   res.set_header("Cache-Control","no-store");res.set_content(renderTemplate(read(file=="index.html"?index:dir/file),v),"text/html; charset=utf-8");
  }catch(const Error&e){res.status=e.status;res.set_content(e.what(),"text/plain; charset=utf-8");}catch(const std::exception&e){std::cerr<<e.what()<<'\n';res.status=500;res.set_content("Ошибка сервера","text/plain; charset=utf-8");}
 }

public:
 explicit App(J conf):db(conf.at("database").get<std::string>()),cfg(std::move(conf)),root(fs::canonical(cfg.at("media_root").get<std::string>())),voiceDir(cfg.value("voice_dir",std::string("data/voice"))),appDir(cfg.value("_app_dir",fs::current_path().string())){auto dbPath=fs::path(cfg.at("database").get<std::string>());if(dbPath.is_relative())dbPath=appDir/dbPath;syncDataDir=dbPath.parent_path();syncConfig=syncDataDir/"site-sync.json";syncLog=syncDataDir/"site-sync.log";db.exec(read(cfg.value("schema",std::string("schema.sql"))));auto columns=db.query("PRAGMA table_info(tours)");bool hasCategory=false;for(const auto&column:columns)if(str(column.value("name",J()))=="category_id")hasCategory=true;if(!hasCategory)db.exec("ALTER TABLE tours ADD COLUMN category_id INTEGER DEFAULT NULL");db.exec("CREATE INDEX IF NOT EXISTS native_tour_category ON tours(category_id,published)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_items(id INTEGER PRIMARY KEY AUTOINCREMENT,tour_id INTEGER NOT NULL,scene_id INTEGER NOT NULL,kind TEXT NOT NULL,body TEXT NOT NULL)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_attempts(id INTEGER PRIMARY KEY AUTOINCREMENT,item_id INTEGER NOT NULL,student_id INTEGER NOT NULL,group_id INTEGER NOT NULL,tour_id INTEGER NOT NULL,lesson TEXT NOT NULL,correct INTEGER NOT NULL,points INTEGER NOT NULL,created_at INTEGER NOT NULL)");
  db.exec("CREATE TABLE IF NOT EXISTS edu_gaze(group_id INTEGER NOT NULL,student_id INTEGER NOT NULL,lesson TEXT NOT NULL,scene_id INTEGER NOT NULL,yaw REAL NOT NULL,pitch REAL NOT NULL,seen INTEGER NOT NULL,PRIMARY KEY(group_id,student_id))");
  db.exec("CREATE TABLE IF NOT EXISTS edu_tour_settings(tour_id INTEGER PRIMARY KEY,launch_mode TEXT NOT NULL DEFAULT 'auto')");
  fs::create_directories(voiceDir);}
 ~App(){if(syncThread.joinable())syncThread.join();}
 std::string liveSnapshot(std::string ip,std::string target,std::string cookieHeader){
  std::lock_guard l(mutex);check(lan(ip),"LAN only",403);
  std::smatch m;check(std::regex_match(target,m,std::regex("/ws\\?group=([1-9][0-9]{0,17})")));
  httplib::Request r;r.method="GET";r.remote_addr=ip;r.params.emplace("group",m[1].str());r.headers.emplace("Cookie",cookieHeader);
  return lesson(r).dump(-1,' ',false,J::error_handler_t::replace);
 }
 void setup(httplib::Server&server){
  for(auto path:{"/","/index.php","/classroom","/classroom.php","/login","/login.php","/student","/student.php","/tour","/tour.php","/viewer","/viewer.php"})server.Get(path,[this](const auto&r,auto&res){page(r,res);});
  auto webDir=fs::path(cfg.value("web_index",std::string("web/index.html"))).parent_path();
  for(auto folder:{"assets","native"})if(fs::is_directory(webDir/folder))server.set_mount_point(std::string("/")+folder,(webDir/folder).string());
  server.Get("/api/server-info",[this](const httplib::Request&r,httplib::Response&res){if(!lan(r.remote_addr)){res.status=403;return;}reply(res,{{"ws_port",cfg.value("ws_port",8081)}});});
  auto handler=[this](const httplib::Request&r,httplib::Response&res){try{std::lock_guard l(mutex);check(lan(r.remote_addr),"LAN only",403);if(r.path=="/api/site-sync.php"){siteSync(r,res);return;}else if(r.path=="/api/mobile.php"){check(r.method=="GET","Method not allowed",405);reply(res,catalog(r));}else if(r.path=="/api/group-lesson.php"){reply(res,lesson(r));}else if(r.path=="/api/classroom-voice.php"){voice(r,res);}else if(r.path=="/api/education.php"){reply(res,education(r));}else{auto a=r.get_param_value("action");bool student=r.path=="/api/student.php";if(a=="local"&&student&&r.method=="POST"){reply(res,enroll(r,J::parse(r.body),res));return;}if(a=="login"&&r.method=="POST"){auto in=J::parse(r.body);auto u=db.one("SELECT * FROM users WHERE username=?",{str(in.at("username"))});auto pw=str(in.at("password"));check(!pw.empty()&&pw.size()<=1024&&!u.is_null()&&u["active"]==1&&u["role"]==(student?J("student"):in.at("role")),"Неверный логин или пароль",401);auto h=str(u["password_hash"]);
#ifdef _WIN32
      check(h.size()==60 && (h.rfind("$2y$",0)==0 || h.rfind("$2b$",0)==0 || h.rfind("$2a$",0)==0) && bcrypt_checkpw(pw.c_str(),h.c_str())==0,"Неверный логин или пароль",401);
#else
      crypt_data cd{};const char* result=crypt_r(pw.c_str(),h.c_str(),&cd);check(result&&h==result,"Неверный логин или пароль",401);
#endif
      reply(res,issue(u,res,student));return;}auto u=auth(r);if(a=="logout"&&r.method=="POST"){if(!student)csrf(r,u);db.query("DELETE FROM native_sessions WHERE token_hash=?",{hash(credential(r))});res.set_header("Set-Cookie","MINIVR=; Max-Age=0; Path=/; HttpOnly; SameSite=Strict");reply(res,{{"ok",true}});}else if(r.method=="GET"&&(a.empty()||a=="groups"||a=="session"))reply(res,{{"name",u["display_name"]},{"role",u["role"]},{"groups",groups(u)},{"csrf",u["csrf"]}});else throw Error(405,"Method not allowed");}}catch(const Error&e){reply(res,{{"error",e.what()},{"code",e.status==401?"session_invalid":"request_failed"}},e.status);}catch(const J::exception&){reply(res,{{"error","Invalid JSON or parameters"}},400);}catch(const std::exception&e){std::cerr<<e.what()<<'\n';reply(res,{{"error","Server error"}},500);}};
  for(auto path:{"/api/mobile.php","/api/student.php","/api/desktop-session.php","/api/group-lesson.php","/api/classroom-voice.php","/api/education.php","/api/site-sync.php"}){server.Get(path,handler);server.Post(path,handler);}
  // Serve media explicitly instead of relying on cpp-httplib mount points.
  // This is reliable with Windows drive paths and nested tile directories.
  server.Get(R"(/(uploads|tiles)/(.+))",[this](const httplib::Request&r,httplib::Response&res){
   std::cerr<<"[MEDIA] request "<<r.path<<std::endl;
   try{
    const auto folder=r.matches[1].str();
    const auto relative=fs::path(r.matches[2].str());
    check(!relative.empty()&&!relative.is_absolute(), "Invalid media path",400);
    for(const auto&part:relative)check(part!=".."&&part!=".", "Invalid media path",400);
    const auto base=fs::canonical(root/folder);
    const auto candidate=(base/relative).lexically_normal();
    const auto relLex=fs::relative(candidate,base);
    check(!relLex.empty()&&!relLex.is_absolute()&&*relLex.begin()!="..","Invalid media path",403);
    // Missing media is a normal 404; canonical() throws for nonexistent paths.
    if(!fs::exists(candidate)||!fs::is_regular_file(candidate)){
      std::cerr<<"[MEDIA] missing file: "<<candidate.string()<<std::endl;
      res.status=404;
      res.set_content("Media file not found","text/plain; charset=utf-8");
      return;
    }
    const auto file=fs::canonical(candidate);
    std::cerr<<"[MEDIA] resolved "<<file.string()<<std::endl;
    const auto rel=fs::relative(file,base);
    check(!rel.empty()&&!rel.is_absolute()&&*rel.begin()!="..","Invalid media path",403);
    auto ext=file.extension().string();
    std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
    std::string mime="application/octet-stream";
    if(ext==".webp")mime="image/webp";else if(ext==".jpg"||ext==".jpeg")mime="image/jpeg";else if(ext==".png")mime="image/png";else if(ext==".glb")mime="model/gltf-binary";else if(ext==".gltf")mime="model/gltf+json";else if(ext==".mp3")mime="audio/mpeg";else if(ext==".m4a")mime="audio/mp4";else if(ext==".ogg")mime="audio/ogg";else if(ext==".wav")mime="audio/wav";else if(ext==".mp4")mime="video/mp4";
    res.set_header("Cache-Control","public, max-age=3600");
    res.set_header("X-Content-Type-Options","nosniff");
    res.set_content(read(file),mime.c_str());
   }catch(const Error&e){res.status=e.status;res.set_content(e.what(),"text/plain; charset=utf-8");}
    catch(const std::exception&e){std::cerr<<e.what()<<'\n';res.status=404;res.set_content("Media file not found","text/plain; charset=utf-8");}
  });
  server.set_file_extension_and_mimetype_mapping("webp","image/webp");server.set_file_extension_and_mimetype_mapping("glb","model/gltf-binary");server.set_file_extension_and_mimetype_mapping("gltf","model/gltf+json");server.set_file_extension_and_mimetype_mapping("m4a","audio/mp4");
  server.Get("/health",[](const auto&,auto&r){reply(r,{{"ok",true},{"server","minivr-native"}});});
 }
};
int main(int argc,char**argv){try{
 const bool bootstrap=argc==7&&std::string(argv[1])=="--bootstrap-teacher";
 const bool checkTeacher=argc==3&&std::string(argv[1])=="--has-teacher";
 if(!bootstrap&&!checkTeacher&&argc!=2){std::cerr<<"Usage: minivr-server config.json | --has-teacher config.json | --bootstrap-teacher config.json username display_name password_hash group_name\\n";return 2;}
 const fs::path configFile=fs::absolute(fs::path(argv[bootstrap||checkTeacher?2:1])).lexically_normal();
 const fs::path base=configFile.parent_path();
 auto cfg=J::parse(read(configFile));
 check(cfg.is_object(),"Configuration must be a JSON object");
 const std::pair<const char*,const char*> defaults[]={{"database","data/minivr.sqlite"},{"schema","schema.sql"},{"media_root","public"},{"voice_dir","data/voice"},{"web_index","web/index.html"}};
 for(const auto&entry:defaults)if(!cfg.contains(entry.first)||!cfg[entry.first].is_string()||str(cfg[entry.first]).empty())cfg[entry.first]=entry.second;
 for(const auto&entry:defaults){fs::path p=cfg.at(entry.first).get<std::string>();if(p.is_relative())p=base/p;cfg[entry.first]=fs::absolute(p).lexically_normal().string();}
 cfg["_app_dir"]=base.string();
 fs::create_directories(fs::path(cfg.at("database").get<std::string>()).parent_path());
 const fs::path mediaRoot=cfg.at("media_root").get<std::string>();
 fs::create_directories(mediaRoot/"uploads");fs::create_directories(mediaRoot/"tiles");
 fs::create_directories(cfg.at("voice_dir").get<std::string>());
 App app(cfg);httplib::Server server;
 server.new_task_queue=[n=std::clamp(cfg.value("threads",8),2,32)]{return new httplib::ThreadPool(n);};
 server.set_payload_max_length(1048576);server.set_read_timeout(10,0);server.set_write_timeout(30,0);app.setup(server);
 int wsPort=cfg.value("ws_port",8081);std::unique_ptr<live::Server> liveServer;
 if(wsPort>0&&wsPort<=65535)liveServer=std::make_unique<live::Server>(cfg.value("bind",std::string("127.0.0.1")),wsPort,[&app](auto ip,auto target,auto cookie){return app.liveSnapshot(ip,target,cookie);});
 std::cerr<<"[START] config="<<configFile.string()<<std::endl;
 std::cerr<<"[START] data_root="<<base.string()<<std::endl;
 std::cerr<<"[START] media_root="<<fs::canonical(mediaRoot).string()<<std::endl;
 for(const auto&name:{"uploads","tiles"}){auto p=mediaRoot/name;std::cerr<<"[START] "<<name<<" exists="<<fs::is_directory(p)<<" path="<<fs::absolute(p).string()<<std::endl;}
 std::cout<<"MiniVR native server listening\n";
 const auto bindAddress=cfg.value("bind",std::string("127.0.0.1"));
 return server.listen(bindAddress.c_str(),cfg.value("port",8080))?0:1;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
