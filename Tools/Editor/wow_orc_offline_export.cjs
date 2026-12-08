'use strict';
// Read-only local CASC adapter for the shipped wow.export 0.2.21 bundle.
// Only an explicit authorized --client is allowed. No UI, client writes, or network.
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const crypto = require('node:crypto');
const readline = require('node:readline');
const ROOT = path.resolve(__dirname, '../..');
const APP = path.join(ROOT, 'Intermediate/Tools/wow.export/app');
const CACHE = path.join(ROOT, 'Intermediate/Tools/wow.export/profile/Default/casc');
const AUTHORIZED_CLIENT = path.resolve('E:/AkStudio/WoWClassicClient/World of Warcraft');
const argv = process.argv.slice(2), clientIndex = argv.indexOf('--client');
if (clientIndex < 0 || !argv[clientIndex+1]) throw Error('Explicit --client directory required');
const CLIENT = path.resolve(argv[clientIndex+1]);
if (CLIENT.toLowerCase() !== AUTHORIZED_CLIENT.toLowerCase()) throw Error('Client directory is not authorized');
const OUT = path.join(ROOT, 'Saved/OrcCitadel/Export_Local_20261207');
const TARGETS = [
  { id:113003, kind:'wmo', name:'world/wmo/kalimdor/buildings/orcgreathall/orcgreathall.wmo' },
  { id:113091, kind:'wmo', name:'world/wmo/kalimdor/buildings/orctower/orctower.wmo' }
];
const report = {scope:{root:ROOT,client:CLIENT,clientReadOnly:true,app:APP,cache:CACHE,output:OUT,network:false,ui:false,nativeMmap:false,cacheWrites:false},bundle:{},build:null,metadataReads:[],files:[],models:[],textures:[],missingPayloads:[],violations:[]};
const inside = (p,b) => {const r=path.relative(b,p);return r===''||(!r.startsWith('..')&&!path.isAbsolute(r));};
const digest = (b,a='md5') => crypto.createHash(a).update(b).digest('hex');
function checkPath(input,write=false){
  if(typeof input!=='string'&&!Buffer.isBuffer(input))throw Error('Explicit file path required');
  const p=path.resolve(String(input)),allowed=write?[OUT]:[APP,CACHE,OUT,CLIENT];
  if(!allowed.some(b=>inside(p,b))){report.violations.push({operation:write?'write':'read',path:p});throw Error('Offline path boundary rejected: '+p);}
  let parent=p;while(!fs.existsSync(parent)){const next=path.dirname(parent);if(next===parent)break;parent=next;}
  if(fs.existsSync(parent)&&!(write?[ROOT]:[ROOT,CLIENT]).some(b=>inside(fs.realpathSync(parent),b)))throw Error('Symlink/junction boundary rejected: '+p);
  return p;
}
const writeMethods=new Set(['writeFile','writeFileSync','appendFile','appendFileSync','mkdir','mkdirSync','createWriteStream']);
const readMethods=new Set(['readFile','readFileSync','readdir','readdirSync','stat','statSync','lstat','lstatSync','access','accessSync','existsSync','createReadStream','realpath','realpathSync']);
function restrictedFs(target){return new Proxy(target,{get(obj,key){
  if(key==='promises')return restrictedFs(fs.promises);if(key==='constants')return fs.constants;
  if(writeMethods.has(key)||readMethods.has(key))return(...a)=>obj[key](checkPath(a[0],writeMethods.has(key)),...a.slice(1));
  if(key==='open'||key==='openSync')return(...a)=>{if(a[1]!==undefined&&a[1]!=='r')throw Error('Read-only handles required');return obj[key](checkPath(a[0]),...a.slice(1));};
  if(['read','readSync','close','closeSync'].includes(key))return obj[key].bind(obj);
  throw Error('Offline filesystem API not allowed: '+String(key));
}});}
const deny=what=>(...a)=>{report.violations.push({operation:what});throw Error('Disabled offline API: '+what);};
function scopedRequire(name){
  if(name==='fs')return restrictedFs(fs);
  if(['path','util','crypto','zlib','events','assert','os'].includes(name))return require(name);
  if(['http','https','child_process','worker_threads','net','tls'].includes(name))return new Proxy({},{get:(_,k)=>deny(name+'.'+String(k))});
  throw Error('Offline module not allowed: '+name);
}
const integrity=JSON.parse(fs.readFileSync(path.join(CACHE,'cacheintegrity'),'utf8'));
function verifiedCache(file){const b=fs.readFileSync(checkPath(file));if(digest(b,'sha1')!==integrity[path.normalize(file)])throw Error('Cache SHA1 missing/mismatch: '+file);return b;}
function glbStats(file){
  const b=fs.readFileSync(file);if(b.toString('ascii',0,4)!=='glTF'||b.readUInt32LE(8)!==b.length)throw Error('Invalid GLB');
  const j=JSON.parse(b.toString('utf8',20,20+b.readUInt32LE(12)).trim());
  const s={meshes:(j.meshes||[]).length,primitives:0,vertices:0,triangles:0,materials:(j.materials||[]).length,embeddedTextures:(j.images||[]).filter(i=>i.bufferView!==undefined).length,uvPrimitives:0,unmaterialedPrimitives:0};
  for(const m of j.meshes||[])for(const p of m.primitives){s.primitives++;s.vertices+=j.accessors[p.attributes.POSITION].count;s.triangles+=(p.indices===undefined?j.accessors[p.attributes.POSITION].count:j.accessors[p.indices].count)/3;if(p.attributes.TEXCOORD_0!==undefined)s.uvPrimitives++;if(p.material===undefined)s.unmaterialedPrimitives++;}
  return s;
}
async function main(){
  fs.mkdirSync(OUT,{recursive:true});if(fs.readdirSync(OUT).length)throw Error('Refusing to overwrite nonempty output: '+OUT);
  const bundleFile=path.join(APP,'src/app.js'),source=fs.readFileSync(bundleFile,'utf8'),split=/^\/\/ src\/app\.js\r?$/m.exec(source)?.index;
  if(split===undefined)throw Error('Bundle entry marker missing');
  report.bundle={path:bundleFile,sha256:digest(Buffer.from(source),'sha256'),entryLine:source.slice(0,split).split('\n').length,version:JSON.parse(fs.readFileSync(path.join(APP,'package.json'),'utf8')).version};
  const context=vm.createContext({require:scopedRequire,Buffer,process:{platform:process.platform,execPath:path.join(APP,'offline-node.exe'),env:{APPDATA:path.join(ROOT,'Intermediate/Tools/Blender')},nextTick:process.nextTick.bind(process)},console,setTimeout,clearTimeout,setImmediate,clearImmediate,TextEncoder,TextDecoder,URL,AbortSignal,BUILD_RELEASE:true,nw:{App:{dataPath:path.dirname(CACHE),manifest:{version:report.bundle.version}}},fetch:deny('fetch')});context.global=context;
  vm.runInContext(source.slice(0,split),context,{filename:bundleFile});
  context.offlineLog={write:(...a)=>{const line=require('util').format(...a);if(!line.startsWith('CDNConfig:'))console.log(line);},timeLog:()=>{},timeEnd:(...a)=>console.log(require('util').format(...a)),openRuntimeLog:deny('nw.Shell')};
  context.offlineMmap={create_virtual_file:()=>({data:null,isMapped:false,mapFile(p){this.data=fs.readFileSync(checkPath(p));this.isMapped=true;return true;},unmap(){this.data=null;this.isMapped=false;}}),release_virtual_files:()=>{}};
  context.offlineCache=class {constructor(key){this.key=key;}async init(){}async getFile(){return null;}async storeFile(){throw Error('Cache writes disabled');}};
  vm.runInContext('require_log=()=>offlineLog;require_mmap=()=>offlineMmap;require_build_cache=()=>offlineCache;require_webp_wasm=()=>({encode:()=>{throw Error("WebP disabled")},decode:()=>{throw Error("WebP disabled")}});',context);
  const get=n=>vm.runInContext(n+'()',context),core=get('require_core');core.view=core.makeNewView();
  core.view.config=JSON.parse(fs.readFileSync(path.join(APP,'src/default_config.jsonc'),'utf8').replace(/^\s*\/\/.*$/gm,''));
  Object.assign(core.view.config,{cascLocale:64,exportDirectory:OUT,overwriteFiles:false,enableSharedTextures:false,enableSharedChildren:false,modelsExportTextures:true,modelsExportAlpha:true,modelsExportAnimations:false,pathFormat:'posix',removePathSpaces:true});
  core.view.$watch=(key,cb,opts)=>{if(opts?.immediate)cb(core.view.config[key.split('.').pop()]);return()=>{};};core.progressLoadingScreen=async()=>{};
  const generics=get('require_generics'),originalExists=generics.fileExists;generics.fileExists=p=>p==='fakebuildconfig'?Promise.resolve(false):originalExists(p);
  const listfile=get('require_listfile'),BufferWrapper=get('require_buffer'),BLTEReader=get('require_blte_reader').BLTEReader,CASC=get('require_casc_source'),CASCLocal=get('require_casc_source_local'),CDNConfig=get('require_cdn_config');
  const lines=readline.createInterface({input:fs.createReadStream(path.join(CACHE,'listfile/listfile.txt')),crlfDelay:Infinity});let count=0;
  for await(const line of lines){const i=line.indexOf(';');if(i>0){listfile.addEntry(Number(line.slice(0,i)),line.slice(i+1).replace(/\\/g,'/'));count++;}}report.listfileCount=count;
  const casc=new CASCLocal(CLIENT);core.view.casc=casc;
  casc.initializeRemoteCASC=deny('CASC remote initialization');casc.prepareDBDManifest=async()=>{};
  casc.getConfigFileWithRemoteFallback=async key=>{const p=casc.formatConfigPath(key),b=fs.readFileSync(checkPath(p));if(digest(b)!==key)throw Error('Config MD5 mismatch '+key);return CDNConfig(b.toString('utf8'));};
  await casc.init();const buildIndex=casc.builds.findIndex(b=>b.Product==='wow_classic_era'&&b.Active==='1');
  casc.build=casc.builds[buildIndex<0?0:buildIndex];report.build=casc.build;
  // Metadata methods use only local journal data; fallback is verified project cache.
  casc.getDataFileWithRemoteFallback=async key=>{
    try{const data=await casc.getDataFile(key);if(!BLTEReader.check(data))throw Error('Invalid local BLTE');report.metadataReads.push({encodingKey:key,source:'client',bytes:data.byteLength});return data;}
    catch(localError){
      const candidates=[path.join(CACHE,'data',key),path.join(CACHE,'builds',casc.build.BuildKey,'encoding'),path.join(CACHE,'builds',casc.build.BuildKey,'root')];
      for(const p of candidates)if(fs.existsSync(p)){try{const b=verifiedCache(p);if(b.toString('ascii',0,4)==='BLTE'&&digest(b.subarray(0,b.readUInt32BE(4)||b.length))===key){report.metadataReads.push({encodingKey:key,source:'verified-cache',path:p});return BufferWrapper.from(b);}}catch(e){}}
      throw Error('Offline metadata missing encodingKey='+key+' local='+localError.message);
    }
  };
  await casc.loadConfigs();await casc.loadIndexes();await casc.loadEncoding();await casc.loadRoot();
  report.metadata={localIndexEntries:casc.localIndexes.size,encodingEntries:casc.encodingKeys.size,rootEntries:casc.rootEntries.size,rootTypes:casc.rootTypes.length,locale:casc.locale};
  const BLP=get('require_blp'),seenTextures=new Set();
  async function load(id,partial=false,suppress=false,support=true,force=false,contentKey=null){
    const rec={id,name:listfile.getByID(id)||null,contentKey,encodingKey:null,status:'pending'};report.files.push(rec);
    try{
      if(contentKey===null){rec.encodingKey=await CASC.prototype.getFile.call(casc,id);for(const [type,key]of casc.rootEntries.get(id))if((casc.rootTypes[type].localeFlags&casc.locale)&&!(casc.rootTypes[type].contentFlags&128)){rec.contentKey=key;break;}}
      else rec.encodingKey=casc.getEncodingKeyForContentKey(contentKey);
      let decoded,localError;
      try{const data=await casc.getDataFile(rec.encodingKey);decoded=new BLTEReader(data,rec.encodingKey,false);decoded.processAllBlocks();rec.source='client';const entry=casc.localIndexes.get(rec.encodingKey.slice(0,18));rec.storage={path:casc.formatDataPath(entry.index),offset:entry.offset+30,bytes:entry.size-30};}
      catch(e){localError=e;for(const p of [path.join(CACHE,'data',rec.encodingKey),path.join(CACHE,'data',rec.encodingKey+'.data')])if(fs.existsSync(p)){const b=verifiedCache(p);decoded=b.toString('ascii',0,4)==='BLTE'?new BLTEReader(BufferWrapper.from(b),rec.encodingKey,false):BufferWrapper.from(b);if(decoded instanceof BLTEReader)decoded.processAllBlocks();rec.source='verified-cache';rec.path=p;break;}}
      if(!decoded)throw Error('Offline payload missing id='+id+' contentKey='+rec.contentKey+' encodingKey='+rec.encodingKey+' local='+localError?.message);
      rec.bytes=decoded.byteLength;rec.decodedMD5=digest(decoded.raw);if(rec.decodedMD5!==rec.contentKey)throw Error('Decoded content MD5 mismatch id='+id);
      rec.status='loaded';
      if(decoded.raw.toString('ascii',0,4)==='BLP2'&&!seenTextures.has(id)){
        const image=new BLP(BufferWrapper.from(decoded.raw)),p=path.join(OUT,'Textures',id+'.png');fs.mkdirSync(path.dirname(p),{recursive:true});const png=image.toPNG(15);await png.writeToFile(p);report.textures.push({id,name:rec.name,path:p,width:image.width,height:image.height,bytes:png.byteLength});seenTextures.add(id);
      }
      decoded.seek(0);return decoded;
    }catch(e){rec.status='failed';rec.error=e.message;report.missingPayloads.push(rec);throw e;}
  }
  casc.getFile=load;casc.getVirtualFileByID=load;casc.getFileStream=deny('unneeded streaming');
  const helper={isCancelled:()=>false,setCurrentTaskMax:()=>{},setCurrentTaskValue:()=>{},setCurrentTaskName:()=>{}};
  for(const t of TARGETS){const model={id:t.id,name:t.name,status:'pending'};report.models.push(model);const start=report.files.length;
    try{
      const data=await load(t.id),exporter=new (get('require_WMOExporter'))(data,t.id);await exporter.wmo.load();
      model.wmo={groupCount:exporter.wmo.groupCount,materialCount:exporter.wmo.materials.length,materials:exporter.wmo.materials,textureNames:exporter.wmo.textureNames,doodadCount:exporter.wmo.doodadCount};
      const out=path.join(OUT,t.name),file=out.replace(/\.wmo$/,'.glb');fs.mkdirSync(path.dirname(out),{recursive:true});await exporter.exportAsGLTF(out,helper,'glb');
      model.path=file;model.stats=glbStats(file);model.dependencies=report.files.slice(start).map(f=>({id:f.id,status:f.status}));
      model.status=model.dependencies.some(f=>f.status==='failed')||model.stats.unmaterialedPrimitives?'partial':'exported';
    }catch(e){model.status='failed';model.error=e.stack;}
  }
  report.outcome=report.models.every(m=>m.status==='exported')?'exported':report.models.some(m=>m.path)?'partial':'blocked';
  report.limitations=['Native WMO GLB exporter includes structural groups and textures, not placed M2 doodad sets. All UV-bearing material primitives are checked; no placeholder geometry is generated.'];
  fs.writeFileSync(path.join(OUT,'offline-export-report.json'),JSON.stringify(report,null,2)+'\n',{flag:'wx'});
  console.log(JSON.stringify({outcome:report.outcome,models:report.models.map(m=>({id:m.id,status:m.status,path:m.path,stats:m.stats,error:m.error})),textures:report.textures.length,missing:report.missingPayloads,violations:report.violations},null,2));
  if(report.outcome!=='exported')process.exitCode=2;
}
main().catch(e=>{console.error(e.stack);process.exitCode=1;});
