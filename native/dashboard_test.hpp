#pragma once
#ifdef KAPOY_RUST_CORE
namespace Dashboard {
struct Collision {size_t operator()(const std::string&)const noexcept{return 0;}};
static void testDashboard(){
 json notes=json::array();
 for(int i=0;i<10000;++i){
  const int k=i%7500;
  json n;
  n["Title"]="Project "+std::to_string(k%317);
  n["Text"]=std::string(96,'x')+" item "+std::to_string(k)+utf8(L" \u2764");
  n["Workspace"]=i%3==0?"Work":"Personal";
  n["Color"]=i%2?"green":"blue";
  n["Category"]=i%4?"Design":"Print";
  n["Favorite"]=i%7==0;
  n["Archived"]=i%13==0;
  n["Trashed"]=i%19==0;
  if(i%11)n["LastEdited"]=i%23;
  if(k%5==0)n["Tasks"]=json::array({json{{"Text","Review Photo"},{"Done",k%2==0}}});
  notes.push_back(std::move(n));
 }
 json fixtures=json::array();
 for(int i=0;i<48;++i){fixtures.push_back(notes[i]);fixtures.push_back(notes[i+7500]);}
 fixtures[3]["Text"]="different";
 fixtures[11]["Tasks"][0]["Done"]=true;
 fixtures[4]["Title"]=utf8(L"\U0001F600");
 fixtures[6]["Text"]=std::string(17000,'x')+" overflow";
 fixtures[7].erase("Title");
 for(const auto& item:fixtures)
  if(searchText(item)!=dashboardSearchText(item))throw std::runtime_error("Search text mismatch");
 if(duplicateFlags<Collision>(fixtures)!=duplicateFlags(fixtures))throw std::runtime_error("Fingerprint collision");
 clearDashboardSearch();
 for(int scope=0;scope<3;++scope)for(int view=0;view<4;++view)
 for(int sort=0;sort<4;++sort)for(int dup=0;dup<2;++dup)for(int variant=0;variant<8;++variant){
  Query q;q.scope=scope;q.view=view;q.sort=sort;q.duplicates=dup!=0;
  if(variant==1)q.terms={L"project",L"review"};
  if(variant==2)q.terms={L"\u2764",L"item"};
  if(variant==3)q.terms={L"overflow"};
  if(variant==4)q.terms={L"\U0001F600"};
  if(variant==5)q.color="green";
  if(variant==6)q.category="Print";
  if(variant==7)q.terms={L"absent"};
  clearDashboardSearch();
  const auto expected=reference(fixtures,q);
  clearDashboardSearch();
  if(hybrid(fixtures,q)!=expected)throw std::runtime_error("Dashboard parity");
 }
 clearDashboardSearch();
 std::ofstream report(fs::temp_directory_path()/L"kapoy-dashboard-qa.txt",std::ios::trunc);
 for(int variant=0;variant<5;++variant){
  Query q;
  if(variant==0)q.terms={L"project",L"review"};
  if(variant==1)q.sort=1;
  if(variant==2)q.sort=2;
  if(variant==3)q.sort=3;
  if(variant==4)q.duplicates=true;
  const auto expected=reference(notes,q);
  long long times[2][5]{};
  for(int trial=0;trial<5;++trial)for(int pass=0;pass<2;++pass){
   const int which=(trial+pass)%2;
   clearDashboardSearch();
   auto start=std::chrono::steady_clock::now();
   auto ids=which?hybrid(notes,q):reference(notes,q);
   times[which][trial]=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
   if(ids!=expected)throw std::runtime_error("Large library dashboard mismatch");
  }
  for(auto& row:times)std::sort(row,row+5);
  report<<"DashboardQA variant="<<variant<<" matches="<<expected.size()<<" cpp_us="<<times[0][2]<<" hybrid_us="<<times[1][2]<<"\n";
 }
 clearDashboardSearch();
}
}
#endif
