// Maintainer step only. PlatformIO validates and embeds the checked-in gzip.
import {build} from 'esbuild';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';
import {readFileSync,writeFileSync,readdirSync} from 'node:fs';
import {gzipSync} from 'node:zlib';
import {createHash} from 'node:crypto';

const dir=fileURLToPath(new URL('.',import.meta.url));
const result=await build({entryPoints:[join(dir,'editor.mjs')],target:'es2020',
  write:false,bundle:true,minify:true,legalComments:'none',charset:'utf8'});
const page=readFileSync(join(dir,'index.html'),'utf8')
  .replace('/* bundle */',()=>result.outputFiles[0].text.replace(/<\/script/gi,'<\\/script'));
const gz=gzipSync(Buffer.from(page),{level:9});
if(gz.length>100*1024) throw Error('Editor exceeds 100 KiB');
const digest=createHash('sha256');
for (const name of ['build.mjs','index.html','editor.mjs',...readdirSync(join(dir,'core')).filter(n=>n.endsWith('.mjs')).sort().map(n=>'core/'+n)]) {
  digest.update(readFileSync(join(dir,name),'utf8').replace(/\r\n/g,'\n'));
}
writeFileSync(join(dir,'editor.html.gz'),gz);
writeFileSync(join(dir,'editor.sha256'),digest.update(gz).digest('hex')+'\n');
console.log('Compressed settings editor',gz.length,'bytes');
