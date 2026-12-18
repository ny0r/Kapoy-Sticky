#pragma once
// Included after dashboardSearchText and the dashboard cache declarations.
namespace Dashboard {
struct Query {
 int scope=0,view=0,sort=0;
 bool duplicates=false;
 std::string color,category;
 std::vector<std::wstring> terms;
};
#ifdef KAPOY_RUST_CORE
struct Wide {const wchar_t* data;size_t length;};
struct Row {Wide category,title;long long edited;unsigned favorite;};
static_assert(sizeof(wchar_t)==2 && sizeof(Wide)==16 && sizeof(Row)==48);
extern "C" bool kapoy_contains(Wide,Wide);
extern "C" bool kapoy_before(const Row*,const Row*);
extern "C" unsigned long long kapoy_fingerprint(const char*,size_t);
// Build one UTF-8 buffer per cache miss. All separators and the field order
// match dashboardSearchText. The app keeps its C runtime locale for its lifetime.
static std::wstring searchText(const json& note){
 std::string bytes;
 auto append=[&](const json& n,const char* key){
  const auto it=n.find(key);
  if(it!=n.end()&&it->is_string())bytes+=it->get_ref<const std::string&>();
 };
 append(note,"Text");
 for(const auto field:{"Title","Tags","Category","Color","Workspace"}){
  bytes.push_back(' ');
  append(note,field);
 }
 auto tasks=note.find("Tasks");
 if(tasks!=note.end()&&tasks->is_array())for(const auto& task:*tasks){
  bytes.push_back(' ');
  append(task,"Text");
 }
 auto text=wide(bytes);
 struct AsciiFold {
  wchar_t table[128];
  AsciiFold(){for(int i=0;i<128;++i)table[i]=wchar_t(towlower(wchar_t(i)));}
 };
 static const AsciiFold fold;
 for(auto& unit:text)unit=unit<128?fold.table[unit]:wchar_t(towlower(unit));
 return text;
}
static Wide borrow(const std::wstring& s){return {s.data(),s.size()};}
#endif
}
static bool dashboardMatches(size_t index,const json& n,const std::vector<std::wstring>& terms,bool hybrid=true){auto it=dashboardSearchCache.find(index);std::wstring temporary;const std::wstring* value=nullptr;if(it!=dashboardSearchCache.end())value=&it->second;else{
#ifdef KAPOY_RUST_CORE
 temporary=hybrid?Dashboard::searchText(n):dashboardSearchText(n);
#else
 temporary=dashboardSearchText(n);
#endif
 size_t bytes=temporary.size()*sizeof(wchar_t);if(bytes<=32768&&dashboardSearchBytes+bytes<=2*1024*1024&&dashboardSearchCache.size()<4096){dashboardSearchBytes+=bytes;value=&dashboardSearchCache.emplace(index,std::move(temporary)).first->second;}else value=&temporary;}return std::all_of(terms.begin(),terms.end(),[&](const std::wstring& term){
#ifdef KAPOY_RUST_CORE
 if(hybrid)return Dashboard::kapoy_contains(Dashboard::borrow(*value),Dashboard::borrow(term));
#endif
 return value->find(term)!=std::wstring::npos;});}
namespace Dashboard {
static std::vector<size_t> reference(const json& notes,const Query& q){
 std::vector<size_t> listIds;
 const auto& [activeWorkspace,listFilter,cardSort,duplicatesOnly,filterColor,filterCategory,terms]=q;
 std::map<std::string,int> signatures;
 if(duplicatesOnly)for(auto& n:notes)if(available(n))++signatures[json::array({str(n,"Title"),str(n,"Text"),n.value("Tasks",json::array())}).dump()];
 for(size_t i=notes.size();i>0;){--i;auto& n=notes[i];
 if(!inViewCpp(n,activeWorkspace,listFilter))continue;
 if(!filterColor.empty()&&str(n,"Color")!=filterColor)continue;
 if(!filterCategory.empty()&&str(n,"Category")!=filterCategory)continue;
 if(duplicatesOnly&&(!available(n)||signatures[json::array({str(n,"Title"),str(n,"Text"),n.value("Tasks",json::array())}).dump()]<2))continue;
 if(!terms.empty()&&!dashboardMatches(i,n,terms,false))continue;listIds.push_back(i);
 }if(cardSort==1||cardSort==3){std::map<size_t,std::pair<std::wstring,std::wstring>> keys;
 for(auto i:listIds){auto& n=notes[i];auto title=wide(str(n,"Title")),category=cardSort==3?wide(str(n,"Category")):L"";
 for(auto& ch:title)ch=towlower(ch);
 for(auto& ch:category)ch=towlower(ch);keys.emplace(i,std::make_pair(std::move(category),std::move(title)));
 }
 std::stable_sort(listIds.begin(),listIds.end(),[&](size_t a,size_t b){return keys.at(a)<keys.at(b);
 });
 }else if(cardSort==2)std::stable_sort(listIds.begin(),listIds.end(),[&](size_t a,size_t b){auto stamp=[](const json& n){auto it=n.find("LastEdited");return it!=n.end()&&it->is_number_integer()?it->get<long long>():0LL;
 };return stamp(notes[a])>stamp(notes[b]);
 });std::stable_partition(listIds.begin(),listIds.end(),[&](size_t i){return flag(notes[i],"Favorite");
 });
 return listIds;
}
#ifdef KAPOY_RUST_CORE
struct SignatureHash {
 size_t operator()(const std::string& signature)const noexcept{
  return kapoy_fingerprint(signature.data(),signature.size());
 }
};
template<class Hash=SignatureHash>
static std::vector<unsigned char> duplicateFlags(const json& notes){
 std::vector<unsigned char> flags(notes.size());
 // Full string equality guards against collisions. Keep one signature per group.
 std::unordered_map<std::string,size_t,Hash> first;
 first.reserve(notes.size());
 for(size_t i=0;i<notes.size();++i){
  const auto& n=notes[i];
  if(!available(n))continue;
  auto key=json::array({str(n,"Title"),str(n,"Text"),n.value("Tasks",json::array())}).dump();
  auto result=first.emplace(std::move(key),i);
  if(!result.second)flags[i]=flags[result.first->second]=1;
 }
 return flags;
}
static std::wstring folded(const json& n,const char* field){
 auto s=wide(str(n,field));
 for(auto& c:s)c=towlower(c);
 return s;
}
static std::vector<size_t> hybrid(const json& notes,const Query& q){
 std::vector<unsigned char> duplicates;
 if(q.duplicates)duplicates=duplicateFlags(notes);
 std::vector<size_t> ids;
 std::vector<size_t> ordinary;
 for(size_t i=notes.size();i>0;){
  --i;
  const auto& n=notes[i];
  if(q.duplicates&&!duplicates[i])continue;
  if(!inView(n,q.scope,q.view))continue;
  if(!q.color.empty()&&str(n,"Color")!=q.color)continue;
  if(!q.category.empty()&&str(n,"Category")!=q.category)continue;
  if(!q.terms.empty()&&!dashboardMatches(i,n,q.terms))continue;
  if(q.sort==0&&!flag(n,"Favorite"))ordinary.push_back(i);
  else ids.push_back(i);
 }
 if(q.sort==0){
  ids.insert(ids.end(),ordinary.begin(),ordinary.end());
  return ids;
 }
 struct Entry {size_t index;Row row;};
 std::vector<Entry> entries;
 entries.reserve(ids.size());
 // Fix storage before borrowing any strings, including inline short strings.
 std::vector<std::pair<std::wstring,std::wstring>> text(q.sort==1||q.sort==3?ids.size():0);
 for(size_t pos=0;pos<ids.size();++pos){
  const auto i=ids[pos];
  const auto& n=notes[i];
  Row row{};
  row.favorite=flag(n,"Favorite");
  if(q.sort==2){
   auto it=n.find("LastEdited");
   if(it!=n.end()&&it->is_number_integer())row.edited=it->get<long long>();
  }else if(!text.empty()){
   auto& keys=text[pos];
   if(q.sort==3)keys.first=folded(n,"Category");
   keys.second=folded(n,"Title");
   row.category=borrow(keys.first);row.title=borrow(keys.second);
  }
  entries.push_back({i,row});
 }
 std::stable_sort(entries.begin(),entries.end(),[](const Entry& a,const Entry& b){
  return kapoy_before(&a.row,&b.row);
 });
 for(size_t pos=0;pos<ids.size();++pos)ids[pos]=entries[pos].index;
 return ids;
}
#endif
}
