const fs=require("fs"),vm=require("vm"),assert=require("assert");
const file=fs.readFileSync("evidence-v16/index.html","utf8");
const fields={};
for(const id of ["series","metric","pair","results","legend","context","quick"]){
  fields[id]={selectedIndex:0};
  assert(file.includes('id="'+id+'"'));
}
const scope={document:{getElementById:id=>fields[id],querySelectorAll:()=>[fields.series,fields.metric,fields.pair]}};
vm.runInNewContext(file.match(/<script>([\s\S]+?)<\/script>/)[1],scope,{timeout:500});
for(let n=0;n<27;++n){
  fields.series.selectedIndex=Math.floor(n/9);
  fields.metric.selectedIndex=Math.floor(n/3)%3;
  fields.pair.selectedIndex=n%3;
  fields.series.onchange();
  let body=fields.results.innerHTML;
  assert.equal((fields.quick.innerHTML.match(/<tr>/g)||[]).length,2);
  assert(!/NaN|undefined|Infinity/.test(fields.quick.innerHTML));
  assert.equal((body.match(/<tr>/g)||[]).length,fields.metric.selectedIndex===1?3:12);
  assert(!/NaN|undefined|Infinity/.test(body));
  assert(fields.legend.textContent.length && fields.context.textContent.length);
}
console.log("All 27 combinations passed");
