// SPDX-License-Identifier: Apache-2.0
// Evaluated once per styled document. Only the runtime holds this closure.
R"panel((() => {
    const defaults = {
        "--text-strong": "#f2f3f5", "--text-default": "#dbdee1",
        "--interactive-icon-default": "#b5bac1", "--interactive-icon-hover": "#fff",
        "--interactive-icon-active": "#f2f3f5", "--background-mod-strong": "#ffffff26",
        "--border-subtle": "#ffffff14", "--radius-sm": "4px", "--font-code": "monospace"
    };
    let sheet, userSheet, rules, hoverSelectors, hits = [], hover, popupRoot;
    const controlIds = new WeakMap();
    let nextControlId = 1, focused = null;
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
        const normal=Object.create(null), important=Object.create(null);
        for (let [name, value] of entries) {
            if (value == null || value === "") continue;
            name = name.trim();
            if (!name.startsWith("--")) name=name.replace(/[A-Z]/g, c => "-" + c.toLowerCase());
            value = String(value).trim();
            const result=/!important$/i.test(value) ? important : normal;
            value=value.replace(/\s*!important$/i,"");
            if (name==="background" && (value.startsWith("#") || value.startsWith("var("))) name="background-color";
            if (name === "margin" || name === "padding") {
                const [t, r=t, b=t, l=r] = value.split(/\s+/);
                sides.forEach((side, i) => result[name + "-" + side] = [t,r,b,l][i]);
            } else result[name] = value;
        }
        return {normal, important:Object.keys(important).length ? important : null};
    }
    function parse(css) {
        const result = [], partsByText = new Map();
        const compile = text => {
            if (!partsByText.has(text)) partsByText.set(text,compilePart(text));
            return partsByText.get(text);
        };
        for (const [,selectors,body] of css.replace(/\/\*[\s\S]*?\*\//g,"").matchAll(/([^{}]+)\{([^{}]*)\}/g)) {
            const props = declarations(body.split(";").filter(d => d.includes(":")).map(d => {
                const i = d.indexOf(":");
                return [d.slice(0,i), d.slice(i+1)];
            }));
            for (const raw of selectors.split(",")) {
                if (result.length >= 512) throw Error("Too many panel selectors");
                const parts = raw.trim().replace(/\s*>\s*/g," > ").split(/\s+/).reverse();
                const tokens=raw.replace(/\[[^\]]*\]/g,".attribute");
                const score=(tokens.match(/#/g)||[]).length*1048576 +
                    (tokens.match(/[.:]/g)||[]).length*1024 + (tokens.match(/(?:^|[\s>])[a-z]/ig)||[]).length;
                if (parts.length <= 96) result.push({parts:parts.map(compile), score, props});
            }
        }
        return result;
    }
    // Compile each compound selector once per stylesheet. Keep the live node
    // and ancestor checks dynamic so class changes and moves take effect.
    const classCache = new WeakMap();
    function classes(node) {
        const value = node.className;
        if (typeof value !== "string" || !value) return null;
        const cached = classCache.get(node);
        if (cached?.value === value) return cached.tokens;
        const tokens = value.split(/\s+/);
        classCache.set(node, {value,tokens});
        return tokens;
    }
    function compilePart(part) {
        if (part === ">") return part;
        const tokens = /([#.])?([\w-]+)|:root|:hover|:focus-visible|:focus-within|:focus|\[([\w-]+)(\*?=)["']?([^"'\]]+)["']?\]|\*/gy;
        const checks = [];
        let wantsHover = false;
        while (tokens.lastIndex < part.length) {
            const m = tokens.exec(part);
            if (!m) return {test: () => false};
            const [,prefix,name,attr,op,expected] = m;
            if (m[0] === "*") continue;
            if (m[0] === ":hover") wantsHover = true;
            else if (m[0] === ":root") checks.push(n => n===(popupRoot||document.body));
            else if (m[0] === ":focus-within") checks.push(n => focused && n.contains(focused));
            else if (m[0] === ":focus" || m[0] === ":focus-visible") checks.push(n => n===focused);
            else if (attr) {
                checks.push(n => {
                    const val = attr === "class" ? n.className : (n.props||n)[attr];
                    return op === "=" ? val === expected : typeof val === "string" && val.includes(expected);
                });
            } else if (prefix === "#") checks.push(n => n.id === name);
            else if (prefix === ".") checks.push(n => classes(n)?.includes(name));
            else {
                const tag = name.toUpperCase();
                checks.push(n => n.tagName === tag);
            }
        }
        return {
            wantsHover,
            test(n, ignoreHover = false) {
                if (!n || !part || (wantsHover && !ignoreHover && !hover?.includes(n))) return false;
                for (const check of checks) if (!check(n)) return false;
                return true;
            }
        };
    }
    function selector(n, parts) {
        if (parts[0] === ">" || !parts[0].test(n)) return false;
        let steps = 0;
        for (let i=1; i<parts.length; i++) {
            const direct = parts[i] === ">";
            if (direct) i++;
            if (!parts[i] || parts[i] === ">") return false;
            do {
                n = n.parentNode;
                if (!n || ++steps>48) return false;
                if (parts[i].test(n)) break;
                if (direct) return false;
            } while (true);
        }
        return true;
    }
    function resolve(s, value) {
        if (!value?.includes("var(")) return value;
        // Expand the innermost fallback first. Bound both work and output
        // even when a variable refers to itself more than once.
        let substitutions=0;
        for (let i=0;i<16 && value.includes("var(");i++) {
            let length=0;
            const next=value.replace(/var\(\s*(--[\w-]+)\s*(?:,\s*([^()]*))?\)/g, (_,name,alt) => {
                const v=s[name] ?? alt ?? "";
                length+=v.length;
                return ++substitutions<=64 && length<=2048 ? v : "";
            });
            if (next===value || next.length>2048 || length>2048 || substitutions>64) return "";
            value=next;
        }
        return value.includes("var(") ? "" : value;
    }
    function pixels(v, em, basis, fallback=0) {
        // Evaluate a bounded sum of lengths with scalar factors. Unsupported
        // math falls back to the property's normal default.
        if (v?.startsWith("calc(") && v.endsWith(")")) {
            const expr=v.slice(5,-1);
            const term=/\s*([+-]?)\s*((?:\d+\.?\d*|\.\d+)(?:px|rem|em|%)?)(?:\s*([*/])\s*([+-]?(?:\d+\.?\d*|\.\d+)))?\s*/gy;
            let total=0;
            for(let i=0;i<16;i++) {
                const m=term.exec(expr);
                if(!m || (i && !m[1])) return fallback;
                const scale=m[3]==="/" ? 1/Number(m[4]) : Number(m[4]??1);
                total+=(m[1]==="-"?-1:1)*pixels(m[2],em,basis)*scale;
                if(!Number.isFinite(total)) return fallback;
                if(term.lastIndex===expr.length) return Math.max(-4096,Math.min(4096,total));
            }
            return fallback;
        }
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
)panel"
#include "panel_motion.inc"
R"panel(    function tree(node, parent, depth, budget) {
        if (depth>48 || --budget.nodes<0) throw Error("Panel tree limit");
        if (node.hidden) return;
        const style = Object.create(parent?.vars ?? defaults);
        let priority;
        for (const r of rules) if (selector(node,r.parts)) {
            Object.assign(style,r.props.normal);
            if (r.props.important) Object.assign(priority ??= Object.create(null),r.props.important);
        }
        const inline=declarations(Object.entries(node.style||{}));
        Object.assign(style,inline.normal,priority,inline.important);
        if (style.display==="none") return;
        const vars = Object.create(parent?.vars ?? defaults);
        for (const k of Object.keys(style)) {
            if (k.startsWith("--")) vars[k] = style[k];
            else style[k] = resolve(style,style[k]);
        }
        const base = parent?.fs ?? 16;
        const item = {node,style,vars,tag:node.tagName,props:node.props||node,children:[],
            pointer:style["pointer-events"] ?? parent?.pointer,
            fs:Math.max(1,Math.min(128,pixels(style["font-size"],base,base,base))),
            fg:color(style.color) || parent?.fg || color(defaults["--text-default"]),
            weight:Number(style["font-weight"])||parent?.weight||400,
            mono:style["font-family"]==="monospace"||parent?.mono,
            underline:style["text-decoration"]==="underline"||parent?.underline};
        applyMotion(item);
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
            if (cs.transform==="translateX(-50%)") c.x-=c.w/2;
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
        if (!(w>0&&h>0)) return;
        const group=item.opacity<1 ? ops.length : -1;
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
        const tab=Number(props.tabIndex??0);
        const enabled=!props.disabled && String(props["aria-disabled"])!=="true";
        const focusable=!popupRoot && enabled && tab>=0 &&
            (action||context||tag==="BUTTON"||props.tabIndex!=null) &&
            !path.some(n => { const p=n.props||n; return p.inert || String(p["aria-hidden"])==="true"; });
        const hint=!popupRoot && (props.title!=null || props.onMouseEnter || props.onMouseLeave ||
            node.onmouseenter || node.onmouseleave || node.listeners?.mouseenter?.length || node.listeners?.mouseleave?.length);
        const interactive = enabled && (action||context||focusable||hoverSelectors.some(sel=>sel.test(node,true)));
        if (item.pointer!=="none" && (hint||interactive)) {
            if ((item.range||focusable) && !controlIds.has(node)) controlIds.set(node,nextControlId++);
            const id=focusable ? controlIds.get(node) : 0;
            const role=item.range ? "slider" : props.role==="link" || tag==="A" ? "link" : "button";
            const value=item.range ? String(props["aria-valuetext"]??props.value??props.min??0).slice(0,128) : "";
            hits.push({x,y,w,h,node,path,action:enabled&&action,context:enabled&&context,tab,id,role,value,
                hand:enabled && (action || s.cursor==="pointer"),
                label:id ? controlName(item) : "",range:enabled&&item.range?controlIds.get(node):0});
        }
        if (tag==="SVG") {
            const vb=(props.viewBox||"0 0 24 24").split(/[ ,]+/).map(Number);
            for (const c of children) if(c.tag==="PATH" && typeof c.props.d==="string") {
                const fill=c.props.fill||props.fill;
                if(fill!=="none") ops.push([2,...rect,color(fill)||fg,c.props.d,...vb]);
            }
        } else if (tag==="IMG") {
            if(props.src==="betterphoenix:media/cover") ops.push([3,...rect,0,radius,item.brightness]);
        } else if (item.range && s.appearance!=="none") {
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
            if(text) ops.push([1,...rect,fg,text,fs,item.weight,item.mono?1:0,item.align||0,item.underline?1:0]);
            for(const c of children) draw(c,x,y,ops,path);
        }
        // Opacity alone does not remove an element from pointer hit testing.
        if(item.opacity===0) ops.length=group;
        else if(group>=0 && ops.length>group) {
            const first=ops[group];
            if(ops.length===group+1 && first[0]<=2) {
                first[5]=(first[5]&0xffffff)+Math.round((first[5]>>>24)*item.opacity)*16777216;
            } else {
                ops.splice(group,0,[4,Math.round(item.opacity*255)]);
                ops.push([5]);
            }
        }
        if(ops.length>4096) throw Error("Panel paint limit");
    }
    function tooltip() {
        if (popupRoot) return;
        const tip=document.panelTooltip;
        const target=tip?.node ?? hover?.find(n=>(n.props||n).title!=null);
        if (!target) return;
        const label=tip ? tip.label : (target.props||target).title;
        if (typeof label!=="string" || !label.trim()) return;
        const area=hits.find(h=>h.node===target);
        if (!area) return;
        return [area.x,area.y,area.w,area.h,label.slice(0,1024),tip?.side??"top",
            tip?.style??"primary",tip?.preventFlip?1:0,tip?0:1];
    }
    function paint(width, popup = false, overrides = "", now = 0, reduced = false) {
        frameTime=now;
        moving=false;
        reduceMotion=reduced || popup;
        hits=[];
        if(popup && popupRoot!==document.popup) { popupRoot=document.popup; hover=undefined; }
        const css=(popup?menuCss:"")+document.head.childNodes.filter(n=>n.tagName==="STYLE").map(n=>n.textContent).join("\n");
        if(css.length>131072) throw Error("Stylesheet too large");
        if(css!==sheet || overrides!==userSheet) {
            rules=parse(css).concat(overrides ? parse(overrides) : []).sort((a,b)=>a.score-b.score);
            userSheet=overrides;
            hoverSelectors=[...new Set(rules.flatMap(r=>r.parts).filter(p=>p.wantsHover))];
            sheet=css;
        }
        const root=tree(popup?popupRoot:document.body,null,0,{nodes:2048});
        layout(root,width,0);
        const ops=[];
        if (root.children.some(item=>item.node.slot==="accountPanel"))
            ops.push([0,0,0,width,root.outerH,color("#1c1c1f"),0]);
        draw(root,0,0,ops,[]);
        if (!popup && focused) {
            const target=hits.find(h=>h.id && h.node===focused);
            if (!target) {
                // Do not call back into a removed plugin component during paint.
                focused=null;
                document.activeElement=document.body;
            }
            else {
                const {x,y,w,h}=target;
                const ink=color(target.node.style?.outlineColor)||color("#93beff");
                for (const box of [[x,y,w,2],[x,y+h-2,w,2],[x,y,2,h],[x+w-2,y,2,h]])
                    ops.push([0,...box,ink,0]);
            }
        }
        return [Math.ceil(root.outerH),ops,hits.map(r=>[r.x,r.y,r.x+r.w,r.y+r.h,r.range,
            r.id,r.label,r.role,r.value,focused===r.node?1:0,r.hand?1:0]),moving?1:0,tooltip()];
    }
)panel"
R"panel(    function send(node,prop,value) {
        if(typeof node.props?.[prop]==="function") {
            if(globalThis.VencordHost?.event) return VencordHost.event(node,prop,value);
            if(document.commitEvent) return document.commitEvent(node,prop,value);
            node.props[prop](value);
        } else {
            node["on"+value.type]?.(value);
            for(const fn of [...(node.listeners?.[value.type]||[])]) fn.call(node,value);
        }
        return true;
    }
    function moveRange(hit,x,type) {
        const {node}=hit, p=node.props||node;
        const min=Number(p.min??0), max=Number(p.max??100);
        const step=p.step==="any"?0:Number(p.step??1);
        if(![min,max,step].every(Number.isFinite)||max<=min||step<0) return false;
        let amount=min+(max-min)*(x-hit.x)/hit.w;
        if(type==="left" || type==="right")
            amount=Number(p.value??min)+(type==="left"?-1:1)*(step||1);
        if(step) amount=min+Math.round((amount-min)/step)*step;
        if(!Number.isFinite(amount)) return false;
        node.valueAsNumber=Math.max(min,Math.min(max,Number(amount.toPrecision(14))));
        node.value=String(node.valueAsNumber);
        const value={type:"input",target:node,currentTarget:node};
        send(node,"onInput",value);
        if(type!=="drag" || node.props?.onChange)
            send(node,"onChange",{...value,type:type==="drag"?"input":"change"});
        return true;
    }
    function controlName(item, depth=0) {
        const {props,text}=item;
        const name=props["aria-label"] || props.alt || props.title || text;
        if (name) return String(name).slice(0,256);
        if (depth<6) for (const child of item.children) {
            const value=controlName(child, depth+1);
            if (value) return value;
        }
        return "";
    }
    function focus(node) {
        if (node===focused) return false;
        const previous=focused;
        focused=node;
        document.activeElement=node || document.body;
        if (previous) send(previous,"onBlur",{type:"blur",target:previous,currentTarget:previous,relatedTarget:node});
        if (node) send(node,"onFocus",{type:"focus",target:node,currentTarget:node,relatedTarget:previous});
        return true;
    }
    function keyboard(key,id) {
        if (key==="blur") return focus(null);
        const choices=hits.filter(h=>h.id && h.node.isConnected && !(h.node.props||h.node).disabled)
            .sort((a,b)=>(a.tab||Infinity)-(b.tab||Infinity));
        const hit=choices.find(h=>id ? h.id===id : h.node===focused);
        if (id && !hit) return false;
        if (!choices.length) return focus(null);
        if (key==="focus") return focus((hit||choices[0]).node);
        const node=hit?.node;
        const backwards=key==="BackTab";
        const e={type:"keydown",key:backwards?"Tab":key,shiftKey:backwards,target:node,currentTarget:node,
            defaultPrevented:false,preventDefault(){this.defaultPrevented=true;},stopPropagation(){}};
        if (node && !id) {
            send(node,"onKeyDown",e);
            if (e.defaultPrevented || !node.isConnected || (node.props||node).disabled) return true;
        }
        if (key==="Tab" || backwards) {
            const at=choices.indexOf(hit);
            const next=!backwards ? at+1 : at<=0 ? choices.length-1 : at-1;
            return focus(choices[next%choices.length].node);
        }
        if (!hit) return false;
        if (hit.range && ["ArrowLeft","ArrowDown","ArrowRight","ArrowUp","Home","End"].includes(key)) {
            if (key==="Home"||key==="End") return moveRange(hit,key==="Home"?hit.x:hit.x+hit.w,"click");
            return moveRange(hit,0,key==="ArrowLeft"||key==="ArrowDown"?"left":"right");
        }
        const context=key==="ContextMenu";
        if (context ? !hit.context : !hit.action || hit.range || (key!=="Enter"&&key!==" ")) return true;
        const x=hit.x+hit.w/2, y=hit.y+hit.h/2;
        send(node,context?"onContextMenu":"onClick",{...e,type:context?"contextmenu":"click",
            button:context?2:0,clientX:x,clientY:y,detail:0});
        return context ? [x,y] : true;
    }
    function event(x,y,type,rangeId=0) {
        if (type.startsWith("key:")) return keyboard(type.slice(4),rangeId);
        if(rangeId) {
            const active=hits.find(h=>h.range===rangeId);
            return !!active && (popupRoot ?? document.body).contains(active.node) && moveRange(active,x,type);
        }
        let hit=hits.findLast(h=>(type==="hover"|| (type==="context" ? h.context : h.action)) &&
            x>=h.x && x<h.x+h.w && y>=h.y && y<h.y+h.h);
        if(type==="hover") {
            if(hover?.[0]===hit?.node) return false;
            const old=hover||[], next=hit?.path||[];
            hover=hit?.path;
            const notify=(node,enter,relatedTarget)=>{
                const type=enter?"mouseenter":"mouseleave";
                const prop=enter?"onMouseEnter":"onMouseLeave";
                if (node.props?.[prop] || node["on"+type] || node.listeners?.[type]?.length)
                    send(node,prop,{type,target:node,currentTarget:node,relatedTarget:relatedTarget??null,clientX:x,clientY:y});
            };
            for (const node of old) if (!next.includes(node)) notify(node,false,next[0]);
            for (let i=next.length-1;i>=0;i--) if (!old.includes(next[i])) notify(next[i],true,old[0]);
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
            if(!hit || (type!=="enter" && !hit.range)) return false;
        }
        if(!hit) return false;
        const {node}=hit;
        const context=type==="context";
        if(!context && hit.range) return type!=="enter" && moveRange(hit,x,type);
        if(type==="drag") return false;
        return send(node,context?"onContextMenu":"onClick",
            {type:context?"contextmenu":"click",target:node,currentTarget:node,button:context?2:0,
             clientX:x,clientY:y,preventDefault(){this.defaultPrevented=true;},stopPropagation(){}});
    }
    return {paint,event};
})())panel"
