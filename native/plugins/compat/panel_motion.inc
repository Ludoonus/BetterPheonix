// SPDX-License-Identifier: Apache-2.0
// One weak entry per transitioning element. Time comes from the host's
// monotonic clock, so input frequency cannot advance the animation.
R"motion(
    const motion = new WeakMap();
    let frameTime = 0, moving = false, reduceMotion = false;
    const curves = {
        ease:[.25,.1,.25,1], "ease-in":[.42,0,1,1],
        "ease-out":[0,0,.58,1], "ease-in-out":[.42,0,.58,1]
    };
    function progress(t, curve) {
        if (!curve || t<=0 || t>=1) return t;
        const cubic = (u,a,b) => ((1-3*b+3*a)*u+3*b-6*a)*u*u+3*a*u;
        let lo=0, hi=1;
        for(let i=0; i<12; i++) {
            const mid=(lo+hi)/2;
            if(cubic(mid,curve[0],curve[2]) < t) lo=mid;
            else hi=mid;
        }
        return cubic((lo+hi)/2,curve[1],curve[3]);
    }
    function duration(text) {
        const m=/^(-?(?:\d+\.?\d*|\.\d+))(ms|s)$/.exec(text);
        if(!m) return null;
        return Math.min(10000,Math.max(-10000,Number(m[1])*(m[2]==="ms"?1:1000)));
    }
    function timing(style) {
        const list = key => style[key]?.split(/\s*,\s*/,16);
        const properties=list("transition-property"), times=list("transition-duration");
        const delays=list("transition-delay"), functions=list("transition-timing-function");
        const values=list("transition") ?? [""];
        const result=Object.create(null);
        for(let i=0; i<(properties??values).length; i++) {
            let property="all", time=null, delay=0, easing="ease";
            for(const token of values[i%values.length].split(/\s+/,6)) {
                if(!token) continue;
                const n=duration(token);
                if(n!==null) {
                    if(time===null) time=n;
                    else delay=n;
                } else if(token==="linear" || Object.hasOwn(curves,token)) easing=token;
                else property=token;
            }
            if(properties) property=properties[i%properties.length];
            if(times) time=duration(times[i%times.length]);
            if(delays) delay=duration(delays[i%delays.length])??0;
            if(functions) easing=functions[i%functions.length];
            if(easing!=="linear" && !Object.hasOwn(curves,easing)) continue;
            for(const name of ["height","opacity","filter"]) {
                if(property===name || property==="all")
                    result[name]={time,delay,curve:curves[easing]};
            }
        }
        return result;
    }
    function sample(track) {
        const t=Math.max(0,Math.min(1,(frameTime-track.start)/track.time));
        return track.from+(track.to-track.from)*progress(t,track.curve);
    }
    function interpolate(state, key, target) {
        const spec=state.spec[key];
        if(!(spec?.time>0) || target===null) {
            // A hover rule can add this property to an existing transition.
            state[key]=target===null ? undefined : {to:target};
            return target;
        }
        let track=state[key];
        if(!track) {
            state[key]={to:target};
            return target;
        }
        if(track.to!==target) {
            const from=track.time ? sample(track) : track.to;
            const distance=track.time && target===track.origin ? Math.abs((from-target)/(track.to-target)) : 1;
            if(from===target || !distance) {
                state[key]={to:target};
                return target;
            }
            track=state[key]={from,to:target,origin:track.to,curve:spec.curve,
                start:frameTime+spec.delay,time:spec.time*distance};
        }
        if(!track.time) return target;
        if(frameTime>=track.start+track.time) {
            state[key]={to:target};
            return target;
        }
        moving=true;
        return sample(track);
    }
    function applyMotion(item) {
        const {node,style:s,fs}=item;
        const opacity=s.opacity?.endsWith("%") ? parseFloat(s.opacity)/100 : Number(s.opacity);
        item.opacity=Number.isFinite(opacity) ? Math.max(0,Math.min(1,opacity)) : 1;
        const light=/^brightness\((\d*\.?\d+)(%)?\)$/.exec(s.filter);
        item.brightness=light ? Math.min(8,Number(light[1])/(light[2]?100:1)) : 1;
        if(reduceMotion || (!s.transition && !s["transition-duration"])) {
            motion.delete(node);
            return;
        }
        const signature=[s.transition,s["transition-duration"],s["transition-property"],
            s["transition-timing-function"],s["transition-delay"]].join("|");
        let state=motion.get(node);
        if(!state) motion.set(node,state={});
        if(state.signature!==signature) {
            state.signature=signature;
            state.spec=timing(s);
        }
        const size=/^(?:\d*\.?\d+)(?:px|em|rem)?$/.test(s.height) ? pixels(s.height,fs,0) : null;
        const h=interpolate(state,"height",size);
        if(h!==null && h!==size) s.height=h+"px";
        item.opacity=interpolate(state,"opacity",item.opacity);
        item.brightness=interpolate(state,"filter",item.brightness);
    }
)motion"
