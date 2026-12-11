(() => {
  // plugins/spotify-crack-js/shim/api-Settings.js
  function definePluginSettings(descriptors) {
    const store = {};
    const onChangeCallbacks = {};
    for (const [key, descriptor] of Object.entries(descriptors)) {
      store[key] = descriptor.default;
      if (typeof descriptor.onChange === "function") onChangeCallbacks[key] = descriptor.onChange;
    }
    return {
      store,
      onChangeCallbacks,
      descriptors,
      set(key, value) {
        store[key] = value;
        const callback = onChangeCallbacks[key];
        if (callback) callback(value);
      }
    };
  }

  // plugins/spotify-crack-js/shim/utils-constants.js
  var Devs = {
    Ven: { id: 541171492731174912n, name: "Ven" },
    afn: { id: 541171492731174912n, name: "afn" },
    KraXen72: { id: 541171492731174912n, name: "KraXen72" },
    Av32000: { id: 541171492731174912n, name: "Av32000" },
    nin0dev: { id: 541171492731174912n, name: "nin0dev" }
  };

  // plugins/spotify-crack-js/shim/utils-types.js
  var OptionType = {
    BOOLEAN: 0,
    STRING: 1,
    FLOAT: 2,
    SELECT: 3,
    SLIDER: 4,
    COLORPICKER: 5,
    ROLE: 6,
    MARKDOWN: 7,
    FILE: 8,
    ACTION: 9,
    SORT: 10
  };
  function definePlugin(plugin) {
    return plugin;
  }

  // plugins/spotify-crack-js/upstream/index.ts
  var settings = definePluginSettings({
    noSpotifyAutoPause: {
      description: "Disable Spotify auto-pause",
      type: OptionType.BOOLEAN,
      default: true,
      restartNeeded: true
    },
    keepSpotifyActivityOnIdle: {
      description: "Keep Spotify activity playing when idling",
      type: OptionType.BOOLEAN,
      default: false,
      restartNeeded: true
    }
  });
  var upstream_default = definePlugin({
    name: "SpotifyCrack",
    description: "Free listen along, no auto-pausing in voice chat, and allows activity to continue playing when idling",
    tags: ["Media", "Utility", "Activity"],
    authors: [Devs.Cyn, Devs.Nuckyz],
    settings,
    patches: [
      {
        find: 'dispatch({type:"SPOTIFY_PROFILE_UPDATE"',
        replacement: {
          match: /SPOTIFY_PROFILE_UPDATE.+?isPremium:(?="premium"===(\i)\.body\.product)/,
          replace: (m, req) => `${m}(${req}.body.product="premium")&&`
        }
      },
      {
        find: "}getPlayableComputerDevices(){",
        replacement: [
          {
            predicate: () => settings.store.noSpotifyAutoPause,
            match: /(?<=function \i\(\){)(?=.{0,200}SPOTIFY_AUTO_PAUSED\))/,
            replace: "return;"
          },
          {
            predicate: () => settings.store.keepSpotifyActivityOnIdle,
            match: /(shouldShowActivity\(\){.{0,50})&&!\i\.\i\.isIdle\(\)/,
            replace: "$1"
          }
        ]
      }
    ]
  });

  // plugins/spotify-crack-js/shim/mount.js
  globalThis.VencordHost = globalThis.VencordHost || {};
  globalThis.VencordHost.registerPlugin = (p) => {
    if (typeof globalThis.__bpRegisterPlugin === "function") globalThis.__bpRegisterPlugin(p);
  };
  if (typeof upstream_default.start === "function") upstream_default.start();
  globalThis.__bpRegisterPlugin && globalThis.__bpRegisterPlugin(upstream_default);
})();
