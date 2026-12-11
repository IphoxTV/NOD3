"use strict";
/*
 * NOD3 private preview ZIP packer. No network, no third-party packages.
 * Deterministic on the same Node/zlib implementation and identical inputs:
 * stable entry order, DOS epoch metadata, no host filesystem timestamps,
 * no random comments, DEFLATE level 9, normalized UTF-8 names.
 * ZIP32 only; intentionally rejects ZIP64 and paths outside package root.
 */
const zlib=require("node:zlib");
function crc32(input){
 const b=Buffer.isBuffer(input)?input:Buffer.from(input);
 let crc=0xffffffff;
 for(const x of b){crc^=x;for(let i=0;i<8;i++)crc=(crc>>>1)^((crc&1)?0xedb88320:0);}
 return (crc^0xffffffff)>>>0;
}
function buildZip(inputFiles){
 if(!Array.isArray(inputFiles)||inputFiles.length===0||inputFiles.length>65535)
  throw Error("ZIP32 requires 1..65535 payload files");
 const files=inputFiles.map(x=>{
  const name=x.name,bytes=x.bytes;
  if(typeof name!=="string"||!name||name.includes("\\")||name.startsWith("/")||
   /^[A-Za-z]:/.test(name)||name.split("/").some(t=>!t||t==="."||t==="..")||
   name.includes("\0")||!Buffer.isBuffer(bytes))throw Error("Unsafe ZIP payload path/content");
  const utf8=Buffer.from(name,"utf8");
  if(utf8.length>65535)throw Error("ZIP name too long");
  if(bytes.length>0xffffffff)throw Error("ZIP64 source not supported");
  return {name,utf8,bytes};
 });
 const names=files.map(f=>f.name);
 if(new Set(names).size!==names.length)throw Error("Duplicate ZIP entries");
 files.sort((a,b)=>Buffer.compare(a.utf8,b.utf8));
 const local=[],central=[];
 let offset=0,centralLength=0;
 for(const f of files){
  const data=zlib.deflateRawSync(f.bytes,{level:9});
  if(data.length>0xffffffff)throw Error("ZIP64 compressed data not supported");
  const crc=crc32(f.bytes),flags=0x0800,method=8,date=0x0021,time=0;
  const lh=Buffer.alloc(30);
  lh.writeUInt32LE(0x04034b50,0);
  lh.writeUInt16LE(20,4);lh.writeUInt16LE(flags,6);lh.writeUInt16LE(method,8);
  lh.writeUInt16LE(time,10);lh.writeUInt16LE(date,12);
  lh.writeUInt32LE(crc,14);lh.writeUInt32LE(data.length,18);
  lh.writeUInt32LE(f.bytes.length,22);lh.writeUInt16LE(f.utf8.length,26);
  lh.writeUInt16LE(0,28);
  local.push(lh,f.utf8,data);
  const ch=Buffer.alloc(46);
  ch.writeUInt32LE(0x02014b50,0);ch.writeUInt16LE(20,4);ch.writeUInt16LE(20,6);
  ch.writeUInt16LE(flags,8);ch.writeUInt16LE(method,10);
  ch.writeUInt16LE(time,12);ch.writeUInt16LE(date,14);
  ch.writeUInt32LE(crc,16);ch.writeUInt32LE(data.length,20);
  ch.writeUInt32LE(f.bytes.length,24);ch.writeUInt16LE(f.utf8.length,28);
  ch.writeUInt16LE(0,30);ch.writeUInt16LE(0,32);ch.writeUInt16LE(0,34);
  ch.writeUInt16LE(0,36);ch.writeUInt32LE(0x00200000,38);
  ch.writeUInt32LE(offset,42);
  central.push(ch,f.utf8);
  centralLength+=ch.length+f.utf8.length;
  offset+=lh.length+f.utf8.length+data.length;
  if(offset>0xffffffff||centralLength>0xffffffff)throw Error("ZIP64 total length not supported");
 }
 const end=Buffer.alloc(22);
 end.writeUInt32LE(0x06054b50,0);
 end.writeUInt16LE(files.length,8);end.writeUInt16LE(files.length,10);
 end.writeUInt32LE(centralLength,12);end.writeUInt32LE(offset,16);
 return Buffer.concat([...local,...central,end],offset+centralLength+end.length);
}
module.exports={crc32,buildZip};
