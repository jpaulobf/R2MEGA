// Scratch planes use a fixed stride in H32 and H40. Geometry packs palette
// index, priority, plane membership, 10-bit source X and 11-bit source Y.
#ifdef WORK_PASS
RWByteAddressBuffer work : register(u0, space1);
#else
ByteAddressBuffer work : register(t1, space0);
#endif
static const uint Raw=0, Background=1, Flags=2, Geometry=3, Color=5, Sprite=7, Backdrop=8;
static const uint Smooth=9, Seed=10, Winner=12, Tint=14, Owner=16, Gradient=18;
uint addr(uint slot, uint i) { return (slot * 71680 + i) * 4; }
uint get(uint slot, uint i) { return work.Load(addr(slot, i)); }
uint sx(uint g) { return (g >> 8) & 1023; }
uint sy(uint g) { return (g >> 18) & 2047; }
uint screen(uint p, uint source, uint y) { return (source + (wordAt(y*6+5) >> (16*p))) & 1023; }
uint avg(uint a, uint b) { return (a & b & 0xffffff) + dim(a ^ b); }
uint3 rgb(uint c) { return uint3(c >> 16, c >> 8, c) & 255; }
uint packRGB(uint3 c) { return (c.r << 16) | (c.g << 8) | c.b; }

#ifdef WORK_PASS
void put(uint slot, uint i, uint value) { work.Store(addr(slot, i), value); }
uint palette(uint base, uint g) { return (g & 63) ? 0xff000000 | wordAt(base + (g & 63)) : 0; }

[numthreads(16,16,1)]
void decode(uint3 id : SV_DispatchThreadID)
{
    uint x=id.x, i=id.y*320+x;
    uint4 off=raster.Load4(id.y*24);
    uint2 state=raster.Load2(id.y*24+16);
    uint count=(state.x >> 19) & 511;
    if (effects & 1) put(Smooth,i,0);
    if (effects & 2)
    {
        [unroll] for (uint p=0; p<2; ++p)
        {
            put(Winner+p,i,0);
            put(Owner+p,i,0xffffffff);
            put(Gradient+p,i,0);
        }
    }
    if (x>=count)
    {
        uint base=off.w+((count+3)>>2)+x-count;
        put(Raw,i,wordAt(base));
        [unroll] for (uint k=0; k<8; ++k)
            put(Background+k,i,state.x>>31 ? wordAt(base+visible-count+(x-count)*7+k) : 0);
        return;
    }
    uint d=state.x | ((wordAt(off.w+(x>>2)) >> (8*(x&3))) & 255);
    uint back=wordAt(off.x+((d>>8)&63));
    bool enabled=(d&128)!=0;
    bool window=(wordAt(off.y+4*(1+(x>>4))+3)&65536)!=0;
    uint a=enabled && (d&(window?262144:65536)) ? planePixel(off.y,x,0,window,state.y) : 0;
    uint b=enabled && (d&131072) ? planePixel(off.z,x,1,false,state.y) : 0;
    bool useA=(a&63) && ((a&64) || !(b&63) || !(b&64));
    uint top=useA?a:b;
    uint tag=(top&63) && (top&128) ? (useA?1:2)+((top&64)>>5) : 255;
    uint bg=(top&63)?wordAt(off.x+(top&63)):back;
    bool sh=enabled && (d&16384);
    if (sh && !((a|b)&64)) bg=dim(bg);
    uint sp=enabled && (d&32768) ? d&127 : 0;
    bool front=(sp&63) && !((top&63) && (top&64) && !(sp&64));
    put(Raw,i,enabled?compose(off,state.y,x,d):back);
    put(Background,i,(tag<<24)|bg);
    put(Flags,i,sp | (sh?16384:0) | (front?32768:0) | (sx(top)<<16));
    if (effects & 6)
    {
        put(Geometry,i,a);
        put(Geometry+1,i,b);
        put(Color,i,palette(off.x,a));
        put(Color+1,i,palette(off.x,b));
        put(Sprite,i,palette(off.x,sp));
        put(Backdrop,i,back);
    }
}

uint sourceX(uint i) { return get(Flags,i)>>16; }
bool matches(uint i, uint c, uint source) { return get(Background,i)==c && sourceX(i)==(source&1023); }
void paint(uint i, uint n, uint c, uint rank)
{
    // Continuous checks win over sparse patterns. Ties follow CPU scan order.
    for (uint k=0; k<n; ++k)
        work.InterlockedMax(addr(Smooth,i+k), (rank<<24)|c);
}

[numthreads(32,1,1)]
void smoothRows(uint3 id : SV_DispatchThreadID)
{
    uint y=id.x;
    if (!y) return;
    uint lo=y*320, hi=lo-320;
    [loop] for (uint x=0; x+3<=visible;)
    {
        uint i=hi+x, a=get(Background,i), b=get(Background,i+1), c=get(Background,i+2);
        uint tag=a>>24, p=(tag-1)&1, source=sourceX(i);
        uint scale=(a==b || b==c)?2:1, phase=(a!=b && scale==2)?1:0;
        if (a==b) b=c;
        if (!tag || tag>4 || tag!=(b>>24) || a==b) { ++x; continue; }
        uint bottom=screen(p,source,y), n=0;
        [loop] while (max(x,bottom)+n<visible)
        {
            bool odd=((n+phase)&scale)!=0;
            if (!matches(i+n,odd?b:a,source+n) || !matches(lo+bottom+n,odd?a:b,source+n)) break;
            ++n;
        }
        if (n<scale*3) { ++x; continue; }
        uint color=avg(a,b);
        paint(i,n,color,11);
        paint(lo+bottom,n,color,10);
        if (y>=3)
        {
            [loop] for (uint j=0; j<n;)
            {
                uint u=screen(p,source+j,y-3), v=screen(p,source+j,y-2), m=0;
                [loop] while (j+m<n && max(u,v)+m<visible)
                {
                    if (!matches(lo-960+u+m,get(Background,i+j+m),source+j+m) ||
                        !matches(lo-640+v+m,get(Background,lo+bottom+j+m),source+j+m)) break;
                    ++m;
                }
                if (m>=max(4u,scale*3))
                {
                    paint(lo-960+u,m,color,13);
                    paint(lo-640+v,m,color,12);
                }
                j+=max(1u,m);
            }
        }
        x+=n;
    }
    if (y<2) return;
    [loop] for (x=0; x+12<=visible;)
    {
        uint i=lo+x, a=get(Background,i), b=get(Background,i+1);
        uint tag=a>>24, p=(tag-1)&1, source=sourceX(i);
        if (!tag || tag>4 || tag!=(b>>24) || a==b || get(Background,i+2)!=a) { ++x; continue; }
        uint u=screen(p,source,y-2), v=screen(p,source,y-1), n=0;
        if (max(u,v)+12>visible) { ++x; continue; }
        uint solid=get(Background,hi+v);
        if (solid!=a && solid!=b) { ++x; continue; }
        [loop] while (max(x,max(u,v))+n<visible)
        {
            uint c=(n&1)?b:a;
            if (!matches(i+n,c,source+n) || !matches(hi+v+n,solid,source+n) ||
                !matches(lo-640+u+n,c,source+n)) break;
            ++n;
        }
        if (n<12) { ++x; continue; }
        uint color=avg(solid,avg(a,b));
        paint(lo-640+u,n,color,2);
        paint(hi+v,n,color,3);
        paint(i,n,color,4);
        x+=n;
    }
}

[numthreads(16,16,1)]
void detect(uint3 id : SV_DispatchThreadID)
{
    uint x=id.x, y=id.y, p=id.z, i=y*320+x;
    if (y+4>224 || x+4>visible) return;
    uint first=get(Geometry+p,i), a=get(Color+p,i), b=get(Color+p,i+1), c=get(Color+p,i+2);
    bool pairStart=bool(a)==bool(b);
    uint second=pairStart?c:b;
    if (!(first&128) || bool(a)==bool(second)) return;
    bool paired=pairStart || bool(b)==bool(c);
    uint span=paired?6:4, scale=paired?2:1, phase=paired && !pairStart ? 1:0;
    uint opaque=a|second;
    if (x+span>visible) return;
    uint starts[4];
    [loop] for (uint r=0; r<4; ++r)
    {
        uint column=screen(p,sx(first),y+r);
        if (column+span>visible) return;
        starts[r]=(y+r)*320+column;
        [loop] for (uint k=0; k<span; ++k)
        {
            uint j=starts[r]+k, g=get(Geometry+p,j);
            bool alternate=((k+phase)&scale)!=0;
            uint expected=(alternate==bool(r&1))?a:second;
            if (!(g&128) || ((g^first)&64) || sx(g)!=((sx(first)+k)&1023) ||
                sy(g)!=((sy(first)+r)&2047) || get(Color+p,j)!=expected) return;
        }
    }
    put(Seed+p,i,(paired?0xb2000000:0x32000000)|(opaque&0xffffff));
    [loop] for (r=0; r<4; ++r)
        for (uint k=0; k<span; ++k)
            work.InterlockedMax(addr(Winner+p,starts[r]+k),i+1);
}

[numthreads(32,1,1)]
void edges(uint3 id : SV_DispatchThreadID)
{
    uint row=id.x*320, p=id.z;
    for (uint k=0; k<visible; ++k)
    {
        uint winner=get(Winner+p,row+k);
        put(Tint+p,row+k,winner?get(Seed+p,winner-1):0);
    }
    [loop] for (int x=1; x+1<int(visible); ++x)
    {
        uint i=row+x, tint=get(Tint+p,i);
        if ((tint>>24)!=50) continue;
        uint edge=get(Geometry+p,i);
        [unroll] for (int dir=-1; dir<=1; dir+=2)
        {
            if (get(Tint+p,i+dir) || get(Tint+p,i-dir)!=tint) continue;
            uint anchor=(edge&63)?edge:get(Geometry+p,i-dir);
            uint hole=0xffffffff;
            [loop] for (int d=1; d<=4; ++d)
            {
                int col=x+dir*d;
                if (col<0 || col>=int(visible)) break;
                uint j=row+col, g=get(Geometry+p,j);
                if (get(Tint+p,j) || !(g&128) || sx(g)!=((sx(edge)+dir*d)&1023) || sy(g)!=sy(edge) ||
                    ((g^anchor)&64) || bool(g&63)!=(bool(edge&63)!=bool(d&1))) break;
                if (!(g&63)) { hole=j; continue; }
                if ((g^anchor)&48) break;
                uint fill=0x1e000000 | (get(Color+p,j)&0xffffff);
                put(Tint+p,j,fill);
                if (hole!=0xffffffff) put(Tint+p,hole,fill);
                hole=0xffffffff;
            }
        }
    }
}

// A long 1x1 mesh can fade into rows with gaps. Only the leftmost seed
// thread scans upward. Keep the seed mask immutable across both passes.
[numthreads(8,8,1)]
void gradient(uint3 id : SV_DispatchThreadID)
{
    uint x=id.x, y=id.y, p=id.z, i=y*320+x;
    uint tint=get(Tint+p,i);
    if (!y || x+16>visible || (tint>>24)!=50 || (x && get(Tint+p,i-1)==tint)) return;
    uint span=1;
    [loop] while (x+span<visible && get(Tint+p,i+span)==tint) ++span;
    if (span<16) return;
    uint first=get(Geometry+p,i), anchor=(first&63)?first:get(Geometry+p,i+1);
    uint above=screen(p,sx(first),y-1), same=0;
    if (above+span>visible) return;
    for (uint k=0; k<span; ++k) if (get(Tint+p,(y-1)*320+above+k)==tint) ++same;
    if (same*4>=span*3) return;
    uint4 rows[33], sums[33]; // offset, first, end, lit; RGB sums and lit count
    rows[0]=uint4(i,0,span,span/2);
    sums[0]=uint4(rgb(tint)*(span/2),span/2);
    uint last=0, populated=0;
    bool sparse=false;
    [loop] for (uint d=1; d<=min(y,32u); ++d)
    {
        uint col=screen(p,sx(first),y-d);
        if (col+span>visible || d>last+2) break;
        uint base=(y-d)*320+col, begin=0, end=0, lit=0;
        uint3 total=0;
        bool valid=true, prev=false;
        [loop] for (uint k=0; k<span; ++k)
        {
            uint g=get(Geometry+p,base+k);
            if (!(g&128) || ((g^anchor)&64) || sy(g)!=((sy(first)-d)&2047) ||
                ((g&63) && (prev || ((g^anchor)&48)))) { valid=false; break; }
            prev=(g&63)!=0;
            if (prev)
            {
                if (!lit) begin=k;
                ++lit;
                end=k+1;
                total+=rgb(get(Color+p,base+k));
            }
        }
        if (!valid || (lit && lit<4)) break;
        rows[d]=uint4(base,begin,end,lit);
        sums[d]=uint4(total,lit);
        if (!lit) continue;
        uint left=max(rows[last].y,begin), right=min(rows[last].z,end);
        if (right<=left) break;
        if (d==last+2)
        {
            rows[d-1].yz=uint2(left,right);
            sparse=true;
        }
        sparse=sparse || lit*5<=(end-begin)*2;
        last=d;
        ++populated;
    }
    if (!sparse || populated<3) return;
    [loop] for (d=1; d<=last; ++d)
    {
        uint4 row=rows[d];
        uint fill=0;
        if (writeGradient)
        {
            uint area=d==last?row.z-row.y:0;
            uint4 sum=0;
            [loop] for (uint n=d-1; n<=min(d+1,last); ++n)
            {
                area+=rows[n].z-rows[n].y;
                sum+=sums[n];
            }
            uint opacity=min(50u,(100*sum.w+area/2)/area);
            fill=(opacity<<24)|packRGB((sum.xyz+sum.w/2)/sum.w);
        }
        [loop] for (uint k=row.y; k<row.z; ++k)
        {
            uint j=row.x+k;
            if (get(Tint+p,j)) continue;
            if (!writeGradient) work.InterlockedMin(addr(Owner+p,j),i);
            else if (get(Owner+p,j)==i) put(Gradient+p,j,fill);
        }
    }
}

#else
uint blend(uint fg, uint bg, bool shadow)
{
    uint opacity=(fg>>24)&127;
    if (shadow) fg=dim(fg);
    uint weighted=packRGB((opacity*rgb(fg)+(100-opacity)*rgb(bg)+50)/100);
    return opacity==50 ? avg(fg,bg) : weighted;
}

// VideoRaster::overlapRows follows the six-word row descriptors.
uint overlapAt(uint i)
{
    uint row=wordAt(224*6+i/320), x=i%320;
    uint start=(row&63)*8, end=((row>>6)&63)*8;
    uint value=0;
    if (x>=start && x<end)
        value=wordAt(224*7+(row>>12)+x-start);
    return value;
}
bool beforeSprite(uint a, uint b)
{
    uint first=overlapAt(a)&255, second=overlapAt(b)&255;
    return first && (!second || first<second);
}

// Mirror TransparencyFrame::spriteMesh. Return the opaque sample plus one.
uint spriteMesh(uint i, uint x, uint y, uint flags)
{
    uint result=0;
    [unroll] for (int dy=-1; dy<=1; dy+=2)
    {
        if (x>=visible || result || uint(int(y)+dy)>=224) continue;
        uint j=i+dy*320, adjacent=get(Flags,j);
        if (!((flags|adjacent)&63)) continue;
        [unroll] for (int dx=-1; dx<=1; dx+=2)
        {
            if (result || uint(int(x)+dx)>=visible) continue;
            bool here=beforeSprite(i,i+dx) && beforeSprite(j+dx,j);
            if (!here && !(beforeSprite(i+dx,i) && beforeSprite(j,j+dx))) continue;
            uint ink=here?i:j, dotIndex=(here?j:i)+dx, key=(here?flags:adjacent)&0x407f;
            if (!(key&63) || ((key&16384) && (key&63)>=62)) continue;
            if ((get(Flags,dotIndex)&0x407f)==key && get(Sprite,dotIndex)==get(Sprite,ink))
                result=ink+1;
        }
    }
    return result;
}

uint recompose(uint i, uint flags, uint2 masks, uint spriteColor)
{
    bool sh=(flags&16384)!=0;
    bool shadow=sh && !((get(Geometry,i)|get(Geometry+1,i))&64);
    uint c=get(Backdrop,i)&0xffffff;
    if (shadow) c=dim(c);
    [unroll] for (uint priority=0; priority<=64; priority+=64)
    {
        [unroll] for (int p=1; p>=0; --p)
        {
            if ((get(Geometry+p,i)&64)!=priority) continue;
            uint layer=get(Color+p,i);
            if (masks[p]) c=blend(masks[p],c,shadow);
            else if (layer) c=shadow?dim(layer):layer&0xffffff;
        }
        uint sp=flags&63;
        if (sp && (flags&64)==priority)
        {
            if (sh && sp==63) c=shadow?c:dim(c);
            else if (sh && sp==62) c=shadow?c*2:dim(c)+0x7e7e7e;
            else
            {
                uint ink=spriteColor&0xffffff;
                if (shadow && !priority && (sp&15)!=14) ink=dim(ink);
                c=ink;
            }
        }
    }
    return c;
}

[numthreads(16,16,1)]
void resolve(uint3 id : SV_DispatchThreadID)
{
    uint i=id.y*320+id.x, flags=get(Flags,i), c=get(Raw,i);
    if ((effects&1) && !(flags&32768) && get(Smooth,i)) c=get(Smooth,i);
    if (effects&6)
    {
        uint2 masks=0;
        if (effects&2) masks=uint2(get(Tint,i)|get(Gradient,i),get(Tint+1,i)|get(Gradient+1,i));
        uint mesh=0;
        if (effects&4) mesh=spriteMesh(i,id.x,id.y,flags);
        if (any(masks) || mesh)
        {
            uint base=flags, color=get(Sprite,i);
            if (mesh==i+1)
            {
                uint data=overlapAt(i);
                base=(flags&~127u)|((data>>8)&127);
                color=packRGB(((data>>uint3(17,21,25))&7)*36);
            }
            c=recompose(i,base,masks,color);
            if (mesh)
            {
                uint fg=(flags&~127u)|(get(Flags,mesh-1)&127);
                c=avg(c,recompose(i,fg,masks,get(Sprite,mesh-1)));
            }
        }
    }
    uint3 result=rgb(c);
    if (id.y&1) result=result*brightness/100;
    image[id.xy]=float4(result,255)/255.0;
}
#endif
