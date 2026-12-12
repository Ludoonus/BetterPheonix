// SPDX-License-Identifier: Apache-2.0
// Evaluated once per styled document. Only the runtime holds this closure.
R"panel((() => {
    const defaults = {
        "--text-strong": "#f2f3f5", "--text-default": "#dbdee1",
        "--interactive-icon-default": "#b5bac1", "--interactive-icon-hover": "#fff",
        "--interactive-icon-active": "#f2f3f5", "--background-mod-strong": "#ffffff26",
        "--border-subtle": "#ffffff14", "--radius-sm": "4px", "--font-code": "monospace"
    };
    let sheet, rules, hoverSelectors, hits = [], hover, popupRoot;
    const menuCss = [
        ".bp-menu{background:#242429;padding:8px;border-radius:10px;color:#f2f3f5;font-size:14px;}",
        ".bp-menu-item{display:flex;gap:10px;align-items:center;padding:8px 10px;border-radius:5px;}",
        ".bp-menu-item:hover{background:#3b3b43;color:#ffffff;}",
        ".bp-menu-hint{font-size:12px;color:#b5bac1;}",
        ".bp-menu-control{padding:8px 10px 4px;}",
        ".bp-menu-separator{height:1px;background:#ffffff22;margin:4px 6px;}"
    ].join("\n");
    const sides = ["top", "right", "bottom", "left"];
    function declarations(entries) {
        const result = {};
        for (let [name, value] of entries) {
            if (value == null || value === "") continue;
            name = name.trim().replace(/[A-Z]/g, c => "-" + c.toLowerCase());
            value = String(value).trim().replace(/\s*!important$/, "");
            if (name === "margin" || name === "padding") {
                const [t, r=t, b=t, l=r] = value.split(/\s+/);
                sides.forEach((side, i) => result[name + "-" + side] = [t,r,b,l][i]);
            } else result[name] = value;
        }
        return result;
    }
    function parse(css) {
        const result = [];
        for (const [,selectors,body] of css.replace(/\/\*[\s\S]*?\*\//g,"").matchAll(/([^{}]+)\{([^{}]*)\}/g)) {
            const props = declarations(body.split(";").filter(d => d.includes(":")).map(d => {
                const i = d.indexOf(":");
                return [d.slice(0,i), d.slice(i+1)];
            }));
            for (const raw of selectors.split(",")) {
                if (result.length >= 512) throw Error("Too many panel selectors");
                const parts = raw.trim().replace(/\s*>\s*/g," > ").split(/\s+/).reverse();
                const score = (raw.match(/#/g)||[]).length * 100 + (raw.match(/[.:\[]/g)||[]).length * 10;
                result.push({parts, score, props});
            }
        }
        return result.sort((a,b) => a.score-b.score);
    }
    function matches(n, part) {
        if (!n) return false;
        let end = 0;
        const tokens = /([#.])?([\w-]+)|:hover|\[([\w-]+)(\*?=)["']?([^"'\]]+)["']?\]|\*/gy;
        while (end < part.length) {
            const m = tokens.exec(part);
            if (!m) return false;
            end = tokens.lastIndex;
            if (m[0] === "*") continue;
            if (m[0] === ":hover") { if (!hover?.includes(n)) return false; }
            else if (m[3]) {
                const val = m[3] === "class" ? n.className : n.props?.[m[3]];
                if (m[4] === "=" ? val !== m[5] : !val?.includes(m[5])) return false;
            } else if (m[1] === "#") { if (n.id !== m[2]) return false; }
            else if (m[1] === ".") { if (!n.className?.split(/\s+/).includes(m[2])) return false; }
            else if (n.tagName !== m[2].toUpperCase()) return false;
        }
        return !!end;
    }
    function selector(n, parts) {
        if (!matches(n,parts[0])) return false;
        let steps = 0;
        for (let i=1; i<parts.length; i++) {
            const direct = parts[i] === ">";
            if (direct) i++;
            if (!parts[i]) return false;
            do {
                n = n.parentNode;
                if (!n || ++steps>48) return false;
                if (matches(n,parts[i])) break;
                if (direct) return false;
            } while (true);
        }
        return true;
    }
    function resolve(s, value) {
        if (!value?.includes("var(")) return value;
        for (let i=0;i<6 && value.includes("var(");i++) {
            value = value.replace(/var\((--[\w-]+)(?:,\s*([^()]+))?\)/g, (_,name,alt) => s[name] ?? alt ?? "");
            if (value.length>2048) throw Error("Variable expansion too large");
        }
        return value;
    }
    function pixels(v, em, basis, fallback=0) {
        const n = parseFloat(v);
        if (!Number.isFinite(n)) return fallback;
        const value = v.endsWith("%") ? n*basis/100 : v.endsWith("rem") ? n*16 : v.endsWith("em") ? n*em : n;
        return Math.max(-4096, Math.min(4096,value));
    }
    function color(v) {
        const mix = /^color-mix\(in \w+,\s*(#[a-f\d]+),\s*transparent (\d+)%\)$/i.exec(v);
        if (mix) return (color(mix[1]) & 0xffffff) + Math.round(255*(1-Number(mix[2])/100))*16777216;
        if (!/^#(?:[\da-f]{3,4}|[\da-f]{6}|[\da-f]{8})$/i.test(v)) return 0;
        const hex = v.length<=5 ? v.slice(1).replace(/./g,"$&$&") : v.slice(1);
        return parseInt((hex.slice(6)||"ff")+hex.slice(0,6),16);
    }
    function tree(node, parent, depth, budget) {
        if (depth>48 || --budget.nodes<0) throw Error("Panel tree limit");
        if (node.hidden) return;
        const style = Object.create(parent?.vars ?? defaults);
        for (const r of rules) if (selector(node,r.parts)) Object.assign(style,r.props);
        Object.assign(style,declarations(Object.entries(node.style||{})));
        if (style.display==="none") return;
        const vars = Object.create(parent?.vars ?? defaults);
        for (const k of Object.keys(style)) {
            if (k.startsWith("--")) vars[k] = style[k];
            else style[k] = resolve(style,style[k]);
        }
        const base = parent?.fs ?? 16;
        const item = {node,style,vars,tag:node.tagName,props:node.props||{},children:[],
            pointer:style["pointer-events"] ?? parent?.pointer,
            fs:Math.max(1,Math.min(128,pixels(style["font-size"],base,base,base))),
            fg:color(style.color) || parent?.fg || color(defaults["--text-default"]),
            weight:Number(style["font-weight"])||parent?.weight||400,
            mono:style["font-family"]==="monospace"||parent?.mono};
        for (const child of node.childNodes||[]) {
            const c=tree(child,item,depth+1,budget);
            if (c) item.children.push(c);
        }
        return item;
    }
    function layout(item, width, height) {
        const {node,tag,style:s,fs,children,props}=item;
        const px=(v,basis=width,fallback=0)=>pixels(v,fs,basis,fallback);
        const [mt,mr,mb,ml]=sides.map(k=>px(s["margin-"+k]));
        const [pt,pr,pb,pl]=sides.map(k=>px(s["padding-"+k]));
        const row=s.display==="flex" ? s["flex-direction"]!=="column" :
            children.length>0 && children.every(c=>c.tag==="SPAN");
        const gap=px(s.gap??props.gap?.toString());
        const text=String(node.textContent||"").slice(0,2048);
        const img=tag==="IMG"||tag==="SVG";
        const range=tag==="INPUT"&&props.type==="range";
        let h=px(s.height,height,0);
        let w=px(s.width,width,img&&h ? h : width-ml-mr);
        if (img && !h) h=w;
        w=Math.max(0,w);
        const inside=Math.max(0,w-pl-pr);
        const flow=children.filter(c=>c.style.position!=="absolute");
        const fixed=flow.map(c=>{
            const cs=c.style;
            const size=pixels(cs.width,c.fs,inside,-1);
            if (size>=0) return size+pixels(cs["margin-left"],c.fs,inside)+pixels(cs["margin-right"],c.fs,inside);
            if (c.tag==="IMG"||c.tag==="SVG") return pixels(cs.height,c.fs,h,-1);
            return -1;
        });
        const total=fixed.reduce((a,b)=>a+Math.max(0,b),0)+Math.max(0,flow.length-1)*gap;
        const space=Math.max(0,inside-total);
        const auto=fixed.filter(x=>x<0).length;
        let offset=row&&!auto&&s["justify-content"]==="center" ? space/2 : 0;
        let used=text ? Math.ceil(fs*1.3) : range ? 24 : 0;
        if (!img) for (let i=0;i<flow.length;i++) {
            const c=flow[i];
            layout(c,row ? (fixed[i]<0?space/auto:fixed[i]) : inside,h);
            c.x+=pl+(row?offset:0);
            c.y+=pt+(row?0:offset);
            if (row) {
                used=Math.max(used,c.outerH);
                offset+=c.outerW+gap;
            } else {
                offset+=c.outerH+gap;
                used=offset-gap;
            }
        }
        if (!h && px(s.height,height,-1)!==0) h=used+pt+pb;
        if(row && s["align-items"]==="center") for(const c of flow)
            c.y+=(h-pt-pb-c.outerH)/2;
        for(const c of children) if(c.style.position==="absolute") {
            const cs=c.style;
            layout(c,inside,h);
            c.x+=pl+px(cs.left,inside);
            c.y+=pt+px(cs.top,h);
            if (cs.right!==undefined) c.align=2;
            if (cs.transform?.includes("translate(-50%")) {
                c.x-=c.w/2;
                c.y-=c.h/2;
                c.align=1;
            }
        }
        Object.assign(item,{x:ml,y:mt,w,h,outerW:w+ml+mr,outerH:h+mt+mb,range,text});
    }
    function draw(item,left,top,ops,ancestors) {
        const {node,tag,style:s,props,fs,fg,children,text,w,h}=item;
        if (!(w>0&&h>0) || Number(s.opacity)===0) return;
        const x=left+item.x,y=top+item.y;
        const rect=[x,y,w,h], path=[node,...ancestors];
        const background=color(s["background-color"]||s.background);
        const radius=pixels(s["border-radius"],fs,w);
        if (background) ops.push([0,...rect,background,radius]);
        if (s["border-bottom"]) {
            const [thickness,,ink]=s["border-bottom"].split(/\s+/);
            const size=pixels(thickness,fs,w);
            ops.push([0,x,y+h-size,w,size,color(ink),0]);
        }
        const action=!!(props.onClick||node.onclick||node.listeners?.click?.length||item.range);
        const context=!!(props.onContextMenu||node.oncontextmenu||node.listeners?.contextmenu?.length);
        if (!props.disabled && item.pointer!=="none" && (action||context||hoverSelectors.some(sel=>matches(node,sel))))
            hits.push({x,y,w,h,node,path,action,context});
        if (tag==="SVG") {
            const vb=(props.viewBox||"0 0 24 24").split(/[ ,]+/).map(Number);
            for (const c of children) if(c.tag==="PATH" && typeof c.props.d==="string") {
                const fill=c.props.fill||props.fill;
                if(fill!=="none") ops.push([2,...rect,color(fill)||fg,c.props.d,...vb]);
            }
        } else if (tag==="IMG") {
            if(props.src==="betterphoenix:media/cover") ops.push([3,...rect,0,radius]);
        } else if (item.range) {
            const min=Number(props.min??0),max=Number(props.max??100);
            const fraction=Math.min(1,Math.max(0,(Number(props.value??min)-min)/(max-min||1)));
            const bar=y+h/2-1.5;
            ops.push([0,x,bar,w,3,color("#ffffff33"),1.5]);
            if (fraction>0) ops.push([0,x,bar,w*fraction,3,color(item.vars["--interactive-icon-active"]),1.5]);
            if (popupRoot) {
                const pos=Math.max(0,Math.min(w-10,w*fraction-5));
                ops.push([0,x+pos,bar-5,10,13,color("#ffffff"),4]);
            }
        } else {
            if(text) ops.push([1,...rect,fg,text,fs,item.weight,item.mono?1:0,item.align||0]);
            for(const c of children) draw(c,x,y,ops,path);
        }
        if(ops.length>4096) throw Error("Panel paint limit");
    }
    function paint(width, popup = false) {
        hits=[];
        if(popup && popupRoot!==document.popup) { popupRoot=document.popup; hover=undefined; }
        const css=(popup?menuCss:"")+document.head.childNodes.filter(n=>n.tagName==="STYLE").map(n=>n.textContent).join("\n");
        if(css.length>131072) throw Error("Stylesheet too large");
        if(css!==sheet) {
            rules=parse(css);
            hoverSelectors=[...new Set(rules.flatMap(r=>r.parts).filter(p=>p.includes(":hover"))
                .map(p=>p.replaceAll(":hover","")||"*"))];
            sheet=css;
        }
        const root=tree(popup?popupRoot:document.body,null,0,{nodes:2048});
        layout(root,width,0);
        const ops=[];
        if (root.children.some(item=>item.node.slot==="accountPanel"))
            ops.push([0,0,0,width,root.outerH,color("#1c1c1f"),0]);
        draw(root,0,0,ops,[]);
        return [Math.ceil(root.outerH),ops,hits.map(r=>[r.x,r.y,r.x+r.w,r.y+r.h])];
    }
    function event(x,y,type) {
        let hit=hits.findLast(h=>(type==="hover"|| (type==="context" ? h.context : h.action)) &&
            x>=h.x && x<h.x+h.w && y>=h.y && y<h.y+h.h);
        if(type==="hover") {
            if(hover?.[0]===hit?.node) return false;
            hover=hit?.path;
            return true;
        }
        if(type==="up" || type==="down" || type==="enter" || type==="left" || type==="right") {
            const choices=hits.filter(h=>h.action);
            if(!choices.length) return false;
            const selected=choices.findIndex(h=>h.node===hover?.[0]);
            if(type==="up" || type==="down") {
                const next=type==="down" ? selected+1 : selected<=0 ? choices.length-1 : selected-1;
                hover=choices[next%choices.length].path;
                return true;
            }
            hit=choices[selected];
            if(!hit || (type!=="enter" && hit.node.props?.type!=="range")) return false;
        }
        if(!hit) return false;
        const {node}=hit, p=node.props||{};
        const context=type==="context";
        const range=!context && p.type==="range";
        if(type==="drag" && !range) return false;
        const min=Number(p.min??0), max=Number(p.max??100);
        let amount=Math.round(min+(max-min)*(x-hit.x)/hit.w);
        if(type==="left" || type==="right") amount=Number(p.value)+(type==="left" ? -1 : 1);
        if(type==="enter" && range) return false;
        const value=range ? Math.max(min,Math.min(max,amount)) :
            {type:context?"contextmenu":"click",target:node,currentTarget:node,button:context?2:0,
             clientX:x,clientY:y,preventDefault(){this.defaultPrevented=true;},stopPropagation(){}};
        const prop=context?"onContextMenu":range?"onChange":"onClick";
        if(typeof p[prop]==="function") {
            if(globalThis.VencordHost?.event) return VencordHost.event(node,prop,value);
            if(document.commitEvent) return document.commitEvent(node,prop,value);
            p[prop](value);
        } else {
            node[prop.toLowerCase()]?.(value);
            for(const fn of [...(node.listeners?.[value.type]||[])]) fn.call(node,value);
        }
        return true;
    }
    return {paint,event};
})())panel"
