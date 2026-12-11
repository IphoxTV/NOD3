"use strict";
/* R3.F: fail-closed structural validator for NOD3-generated PE64 images.
 * Pure binary inspection: NOT a proof of x64 ABI, CFG, GC or exception safety. */
const fs=require("node:fs");
function need(ok,message){if(!ok)throw Error("PE64 INVALID: "+message);}
function inspect(data){
 const b=Buffer.isBuffer(data)?data:fs.readFileSync(data);
 const size=b.length;
 function range(p,n,label){need(Number.isSafeInteger(p)&&Number.isSafeInteger(n)&&p>=0&&n>=0&&p+n<=size,label+" outside file");}
 function u16(p){range(p,2,"u16");return b.readUInt16LE(p);}
 function u32(p){range(p,4,"u32");return b.readUInt32LE(p);}
 function align(x,n){return Math.ceil(x/n)*n;}
 need(size>=1024&&b.toString("ascii",0,2)==="MZ","missing DOS signature");
 const pe=u32(0x3c);range(pe,24,"PE header");need(b.toString("hex",pe,pe+4)==="50450000","PE signature");
 const coff=pe+4,nsec=u16(coff+2),op=coff+20,osize=u16(coff+16);
 need(u16(coff)===0x8664,"wrong machine");
 need(nsec>=2&&nsec<=16,"section count");
 range(op,osize,"optional header");need(osize>=240&&u16(op)===0x20b,"PE32+ header");
 const fileAlign=u32(op+36),secAlign=u32(op+32),headers=u32(op+60),imageSize=u32(op+56);
 need(fileAlign===512&&secAlign===4096,"NOD3 alignment changed");
 need(headers%512===0&&headers>=op+osize+nsec*40&&headers<=size,"invalid header size");
 need(u32(op+108)>=16,"data directory count");
 const flags=u16(op+70);need((flags&0x100)!==0,"NX missing");
 need((flags&0x4000)===0,"CFG claimed without qualification");
 const sections=[];
 for(let i=0;i<nsec;i++){
  const p=op+osize+i*40;range(p,40,"section header");
  const name=b.toString("ascii",p,p+8).replace(/\0.*$/,""),virtualSize=u32(p+8),rva=u32(p+12),
    rawSize=u32(p+16),rawOffset=u32(p+20),characteristics=u32(p+36);
  need(rawSize>0&&virtualSize>0&&rawOffset%512===0&&rawSize%512===0,name+" raw alignment/size");
  need(rva%4096===0,name+" RVA alignment");need(rawOffset>=headers,name+" overlaps headers");
  range(rawOffset,rawSize,name+" data");
  need(rva+align(Math.max(virtualSize,rawSize),secAlign)<=imageSize,name+" virtual extent outside image");
  sections.push({name,virtualSize,rva,rawSize,rawOffset,characteristics});
 }
 need(new Set(sections.map(s=>s.name)).size===sections.length,"repeated sections");
 const sortedRaw=sections.slice().sort((a,b)=>a.rawOffset-b.rawOffset);
 const sortedRva=sections.slice().sort((a,b)=>a.rva-b.rva);
 for(let i=1;i<sections.length;i++){
  const a=sortedRaw[i-1],c=sortedRaw[i];
  need(a.rawOffset+a.rawSize<=c.rawOffset,"overlapping raw sections");
  const v=sortedRva[i-1],w=sortedRva[i];
  need(v.rva+align(Math.max(v.virtualSize,v.rawSize),secAlign)<=w.rva,"overlapping RVA sections");
 }
 need(imageSize===align(sortedRva.at(-1).rva+Math.max(sortedRva.at(-1).virtualSize,sortedRva.at(-1).rawSize),secAlign),"SizeOfImage mismatch");
 const names=sections.map(s=>s.name),isUnwind=names.includes(".pdata");
 need(names.join(",")===(isUnwind?".text,.data,.reloc,.pdata,.xdata":names.includes(".reloc")?".text,.data,.reloc":".text,.data"),"unexpected section order/profile");
 const text=sections[0],dat=sections[1],entry=u32(op+16);
 need(entry>=text.rva&&entry<text.rva+text.virtualSize,"entrypoint outside .text");
 need((text.characteristics>>>29)===3,".text must be RX");
 need((dat.characteristics>>>29)===6,".data must be RW");
 function dir(id){const p=op+112+id*8;return {rva:u32(p),size:u32(p+4)};}
 function map(rva,n,label){
  const s=sections.find(x=>rva>=x.rva&&rva+n<=x.rva+x.virtualSize);
  need(!!s,label+" unmapped RVA");
  const off=s.rawOffset+rva-s.rva;
  range(off,n,label);return {s,off};
 }
 const imp=dir(1),exc=dir(3),rel=dir(5),iat=dir(12);
 need(imp.rva!==0&&imp.size>=20&&iat.rva!==0&&iat.size>0,"missing imports/IAT");
 need(map(imp.rva,imp.size,"import directory").s.name===".data","imports not .data");
 need(map(iat.rva,iat.size,"IAT").s.name===".data","IAT not .data");
 const aslr=!!(flags&0x40);
 if(aslr){
  need(!!(flags&0x20)&&rel.rva!==0&&rel.size>=12,"ASLR requires relocation directory");
  const m=map(rel.rva,rel.size,"base relocations");
  need(m.s.name===".reloc","base relocation misplaced");
  let at=m.off,remain=rel.size,entryCount=0,dir64=0;
  while(remain){
   need(remain>=8,"truncated relocation block");
   const page=u32(at),length=u32(at+4);
   need(page%4096===0&&length>=8&&length%4===0&&length<=remain,"invalid relocation block");
   for(let i=8;i<length;i+=2){const w=u16(at+i),kind=w>>12,disp=w&4095;
    need(kind===0||kind===10,"unknown relocation type");
    if(kind===10){dir64++;need(map(page+disp,8,"DIR64 fixup").s.name!==".reloc","relocation self-reference");}
    entryCount++;
   }
   at+=length;remain-=length;
  }
  need(entryCount>0,"empty relocation table");
  var reloc={entries:entryCount,dir64,onlyAbsolutePadding:dir64===0};
 }else{
  need(rel.rva===0&&rel.size===0,"relocations present with non-ASLR profile");
  var reloc={entries:0,dir64:0,onlyAbsolutePadding:false};
 }
 let frames=0,chained=0;
 if(isUnwind){
  const pd=sections.find(s=>s.name===".pdata"),xd=sections.find(s=>s.name===".xdata");
  need(!!pd&&!!xd&&exc.rva===pd.rva&&exc.size===pd.virtualSize&&exc.size%12===0&&exc.size>0,"exception directory mismatch");
  need(map(exc.rva,exc.size,"pdata").s===pd,"pdata outside section");
  frames=exc.size/12;let prevEnd=0;
  for(let i=0;i<frames;i++){
   const e=pd.rawOffset+12*i,begin=u32(e),end=u32(e+4),uw=u32(e+8);
   need(begin>=text.rva&&end<=text.rva+text.virtualSize&&begin<end,"runtime function not in code");
   need(begin>=prevEnd,"unsorted/overlapping runtime functions");prevEnd=end;
   const m=map(uw,4,"UNWIND_INFO");
   need(m.s===xd&&uw%4===0,"unwind metadata out of bounds/alignment");
   const version=b[m.off]&7,kind=b[m.off]>>3,slots=b[m.off+2],used=4+align(slots*2,4);
   need(version===1&&[0,1,2,4].includes(kind),"invalid Win64 unwind version/flags");
   const extra=(kind===4?12:kind===1||kind===2?4:0);
   need(map(uw,used+extra,"unwind codes").s===xd,"unwind codes cross section");
   if(kind===4){
    chained++;
    const base=m.off+used,cb=u32(base),ce=u32(base+4),cu=u32(base+8);
    need(cb>=text.rva&&ce<=text.rva+text.virtualSize&&cb<ce,"chained function outside .text");
    need(map(cu,4,"chained unwind").s===xd,"invalid chained info pointer");
   }
  }
 }else need(exc.rva===0&&exc.size===0,"exception directory without pdata");
 return {size,aslr,frames,chained,reloc,sectionNames:names,nx:true,integrity:true};
}
module.exports={inspect};
