// SPDX-License-Identifier: Apache-2.0
// Each QuickJS context owns its method wrappers. Native client code and
// objects in other workers are never exposed to these callbacks.
R"PATCH(
    const patches = (() => {
        const slots = new Set();
        let count = 0;

        function invoke(hook, receiver, args, extra) {
            try {
                return hook.type === "before"
                    ? hook.callback(receiver, args)
                    : hook.callback(receiver, args, extra);
            } catch (error) {
                try { console.error("Patcher " + hook.caller + " " + hook.type, String(error)); } catch {}
            }
        }

        // Snapshot each phase separately. A before callback may unregister
        // an after callback, or register a replacement for this same call.
        function wrap(slot, original) {
            const phase = type => slot.hooks.filter(h => h.type === type);
            function wrapped(...args) {
                if (!slot.hooks.length) return Reflect.apply(original, this, args);
                for (const hook of phase("before")) invoke(hook, this, args);
                let value;
                const replacements = phase("instead");
                if (!replacements.length) {
                    value = Reflect.apply(original, this, args);
                } else {
                    // The next callback chooses the receiver and arguments.
                    // Preserve a downstream result if a caller omits return.
                    function proceed(index) {
                        return function (...params) {
                            if (index === replacements.length) {
                                const result = Reflect.apply(original, this, params);
                                if (value === undefined) value = result;
                                return result;
                            }
                            const result = invoke(replacements[index], this, params, proceed(index + 1));
                            if (result !== undefined) value = result;
                            return value;
                        };
                    }
                    proceed(0).apply(this, args);
                }
                for (const hook of phase("after")) {
                    const result = invoke(hook, this, args, value);
                    if (result !== undefined) value = result;
                }
                return value;
            }
            return Object.assign(wrapped, original, {
                __originalFunction: original, toString: () => original.toString()
            });
        }

        function release(slot) {
            slots.delete(slot);
            count -= slot.hooks.length;
            slot.hooks.length = 0;
            const {target, key, previous, wrapper} = slot;
            // Leave a replacement installed by the plugin itself intact.
            if (Object.getOwnPropertyDescriptor(target, key)?.value !== wrapper) return;
            if (previous) Object.defineProperty(target, key, previous);
            else Reflect.deleteProperty(target, key);
        }

        function register(type, caller, target, key, callback) {
            if (typeof caller !== "string" || typeof key !== "string" || typeof callback !== "function")
                throw TypeError("Expected caller, method name and callback");
            if (target == null) return null;
            if (typeof target !== "function" && typeof target !== "object")
                throw TypeError("Expected a JavaScript module or prototype");
            if (count >= 4096) throw RangeError("Too many active patches");
            const previous = Object.getOwnPropertyDescriptor(target, key);
            if (previous && !previous.writable) return null;
            const current = target[key];
            if (current != null && typeof current !== "function") return null;

            let slot;
            for (const entry of slots) {
                if (entry.target === target && entry.key === key && entry.wrapper === current) {
                    slot = entry;
                    break;
                }
            }
            if (!slot) {
                if (!previous && !Object.isExtensible(target)) return null;
                slot = {target, key, previous, hooks: [], next: 0};
                slot.wrapper = wrap(slot, current ?? function () {});
                Object.defineProperty(target, key, previous ? {value: slot.wrapper} :
                    {value: slot.wrapper, configurable: true, writable: true, enumerable: true});
                slots.add(slot);
            }
            const hook = {
                caller, type, callback, id: slot.next++, pluginSource: null,
                unpatch() {
                    const index = slot.hooks.indexOf(hook);
                    if (index < 0) return;
                    slot.hooks.splice(index, 1);
                    count--;
                    if (!slot.hooks.length) release(slot);
                }
            };
            slot.hooks.push(hook);
            count++;
            return hook.unpatch;
        }

        function byCaller(name) {
            const matches = [];
            for (const slot of slots)
                for (const hook of slot.hooks)
                    if (hook.caller === name) matches.push(hook);
            return matches;
        }
        function scope(name) {
            const bind = type => name === undefined
                ? (caller, target, key, fn) => register(type, caller, target, key, fn)
                : (target, key, fn) => register(type, name, target, key, fn);
            return Object.freeze({
                before: bind("before"), instead: bind("instead"), after: bind("after"),
                getPatchesByCaller: caller => byCaller(name ?? caller),
                unpatchAll(caller) {
                    for (const hook of byCaller(name ?? caller)) hook.unpatch();
                }
            });
        }
        return {
            scope,
            clear() {
                for (const slot of [...slots]) {
                    try { release(slot); } catch {} // A plugin may freeze its objects during stop.
                }
            }
        };
    })();
)PATCH"
