
  var Module = typeof Module !== 'undefined' ? Module : {};

  if (!Module['expectedDataFileDownloads']) Module['expectedDataFileDownloads'] = 0;
  Module['expectedDataFileDownloads']++;
  (() => {
    // Do not attempt to redownload the virtual filesystem data when in a pthread or a Wasm Worker context.
    var isPthread = typeof ENVIRONMENT_IS_PTHREAD !== 'undefined' && ENVIRONMENT_IS_PTHREAD;
    var isWasmWorker = typeof ENVIRONMENT_IS_WASM_WORKER !== 'undefined' && ENVIRONMENT_IS_WASM_WORKER;
    if (isPthread || isWasmWorker) return;
    var isNode = globalThis.process && globalThis.process.versions && globalThis.process.versions.node && globalThis.process.type != 'renderer';
    async function loadPackage(metadata) {

      var PACKAGE_PATH = '';
      if (typeof window === 'object') {
        PACKAGE_PATH = window['encodeURIComponent'](window.location.pathname.substring(0, window.location.pathname.lastIndexOf('/')) + '/');
      } else if (typeof process === 'undefined' && typeof location !== 'undefined') {
        // web worker
        PACKAGE_PATH = encodeURIComponent(location.pathname.substring(0, location.pathname.lastIndexOf('/')) + '/');
      }
      var PACKAGE_NAME = 'rockboxui.data';
      var REMOTE_PACKAGE_BASE = 'rockboxui.data';
      var REMOTE_PACKAGE_NAME = Module['locateFile'] ? Module['locateFile'](REMOTE_PACKAGE_BASE, '') : REMOTE_PACKAGE_BASE;
      var REMOTE_PACKAGE_SIZE = metadata['remote_package_size'];

      async function fetchRemotePackage(packageName, packageSize) {
        if (isNode) {
          var contents = require('fs').readFileSync(packageName);
          return new Uint8Array(contents).buffer;
        }
        if (!Module['dataFileDownloads']) Module['dataFileDownloads'] = {};
        try {
          var response = await fetch(packageName);
        } catch (e) {
          throw new Error(`Network Error: ${packageName}`, {e});
        }
        if (!response.ok) {
          throw new Error(`${response.status}: ${response.url}`);
        }

        const chunks = [];
        const headers = response.headers;
        const total = Number(headers.get('Content-Length') || packageSize);
        let loaded = 0;

        Module['setStatus'] && Module['setStatus']('Downloading data...');
        const reader = response.body.getReader();

        while (1) {
          var {done, value} = await reader.read();
          if (done) break;
          chunks.push(value);
          loaded += value.length;
          Module['dataFileDownloads'][packageName] = {loaded, total};

          let totalLoaded = 0;
          let totalSize = 0;

          for (const download of Object.values(Module['dataFileDownloads'])) {
            totalLoaded += download.loaded;
            totalSize += download.total;
          }

          Module['setStatus'] && Module['setStatus'](`Downloading data... (${totalLoaded}/${totalSize})`);
        }

        const packageData = new Uint8Array(chunks.map((c) => c.length).reduce((a, b) => a + b, 0));
        let offset = 0;
        for (const chunk of chunks) {
          packageData.set(chunk, offset);
          offset += chunk.length;
        }
        return packageData.buffer;
      }

      var fetchPromise;
      var fetched = Module['getPreloadedPackage'] && Module['getPreloadedPackage'](REMOTE_PACKAGE_NAME, REMOTE_PACKAGE_SIZE);

      if (!fetched) {
        // Note that we don't use await here because we want to execute the
        // the rest of this function immediately.
        fetchPromise = fetchRemotePackage(REMOTE_PACKAGE_NAME, REMOTE_PACKAGE_SIZE);
      }

    async function runWithFS(Module) {

      function assert(check, msg) {
        if (!check) throw new Error(msg);
      }
Module['FS_createPath']("/", "simdisk", true, true);
Module['FS_createPath']("/simdisk", ".rockbox", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "codepages", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "docs", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "icons", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "langs", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "themes", true, true);
Module['FS_createPath']("/simdisk/.rockbox", "wps", true, true);
Module['FS_createPath']("/simdisk/.rockbox/wps", "iclassic_square", true, true);
Module['FS_createPath']("/simdisk/.rockbox/wps", "iclassic_square_dark", true, true);
Module['FS_createPath']("/simdisk/.rockbox/wps", "iclassic_square_light", true, true);
Module['FS_createPath']("/simdisk/.rockbox/wps", "scrim", true, true);
Module['FS_createPath']("/simdisk/.rockbox/wps", "scrim_p", true, true);

      async function processPackageData(arrayBuffer) {
        assert(arrayBuffer, 'Loading data file failed.');
        assert(arrayBuffer.constructor.name === ArrayBuffer.name, 'bad input to processPackageData ' + arrayBuffer.constructor.name);
        var byteArray = new Uint8Array(arrayBuffer);
        var curr;
        // Reuse the bytearray from the XHR as the source for file reads.
          for (var file of metadata['files']) {
            var name = file['filename'];
            var data = byteArray.subarray(file['start'], file['end']);
            // canOwn this data in the filesystem, it is a slice into the heap that will never change
        Module['FS_createDataFile'](name, null, data, true, true, true);
          }
          Module['removeRunDependency']('datafile_rockboxui.data');
      }
      Module['addRunDependency']('datafile_rockboxui.data');

      if (!Module['preloadResults']) Module['preloadResults'] = {};

      Module['preloadResults'][PACKAGE_NAME] = {fromCache: false};
      if (!fetched) {
        fetched = await fetchPromise;
      }
      await processPackageData(fetched);

    }
    // Detect whether the module JS file has already been loaded.
    if (Module['FS_createPath']) {
      runWithFS(Module);
    } else {
      if (!Module['preRun']) Module['preRun'] = [];
      Module['preRun'].push(runWithFS); // FS is not initialized yet, wait for it
    }

    }
    loadPackage({"files": [{"filename": "/simdisk/.rockbox/bookmark.ignore", "start": 0, "end": 0}, {"filename": "/simdisk/.rockbox/codepages/932.cp", "start": 0, "end": 65536}, {"filename": "/simdisk/.rockbox/codepages/936.cp", "start": 65536, "end": 131072}, {"filename": "/simdisk/.rockbox/codepages/949.cp", "start": 131072, "end": 196608}, {"filename": "/simdisk/.rockbox/codepages/950.cp", "start": 196608, "end": 262144}, {"filename": "/simdisk/.rockbox/codepages/iso.cp", "start": 262144, "end": 264448}, {"filename": "/simdisk/.rockbox/database.ignore", "start": 264448, "end": 264448}, {"filename": "/simdisk/.rockbox/default-config.cfg", "start": 264448, "end": 265331}, {"filename": "/simdisk/.rockbox/docs/COPYING.txt", "start": 265331, "end": 280458}, {"filename": "/simdisk/.rockbox/docs/LICENSES.txt", "start": 280458, "end": 317978}, {"filename": "/simdisk/.rockbox/docs/sample.colours", "start": 317978, "end": 318060}, {"filename": "/simdisk/.rockbox/docs/sample.icons", "start": 318060, "end": 318289}, {"filename": "/simdisk/.rockbox/docs/settings-help.txt", "start": 318289, "end": 431895}, {"filename": "/simdisk/.rockbox/icons/line_in.png", "start": 431895, "end": 435511}, {"filename": "/simdisk/.rockbox/icons/tango_icons.16x16.bmp", "start": 435511, "end": 468401}, {"filename": "/simdisk/.rockbox/icons/tango_icons_viewers.16x16.bmp", "start": 468401, "end": 479787}, {"filename": "/simdisk/.rockbox/icons/viewers.6x8x16.bmp", "start": 479787, "end": 481921}, {"filename": "/simdisk/.rockbox/langs/InvalidVoice_english.talk", "start": 481921, "end": 486037}, {"filename": "/simdisk/.rockbox/langs/arabic.lng", "start": 486037, "end": 521767}, {"filename": "/simdisk/.rockbox/langs/basque.lng", "start": 521767, "end": 555821}, {"filename": "/simdisk/.rockbox/langs/bulgarian.lng", "start": 555821, "end": 604996}, {"filename": "/simdisk/.rockbox/langs/catala.lng", "start": 604996, "end": 639900}, {"filename": "/simdisk/.rockbox/langs/chinese-simp.lng", "start": 639900, "end": 673669}, {"filename": "/simdisk/.rockbox/langs/chinese-trad.lng", "start": 673669, "end": 707447}, {"filename": "/simdisk/.rockbox/langs/czech.lng", "start": 707447, "end": 743114}, {"filename": "/simdisk/.rockbox/langs/dansk.lng", "start": 743114, "end": 776843}, {"filename": "/simdisk/.rockbox/langs/deutsch.lng", "start": 776843, "end": 815464}, {"filename": "/simdisk/.rockbox/langs/eesti.lng", "start": 815464, "end": 848942}, {"filename": "/simdisk/.rockbox/langs/english-us.lng", "start": 848942, "end": 881698}, {"filename": "/simdisk/.rockbox/langs/english.lng", "start": 881698, "end": 914492}, {"filename": "/simdisk/.rockbox/langs/espanol.lng", "start": 914492, "end": 955653}, {"filename": "/simdisk/.rockbox/langs/esperanto.lng", "start": 955653, "end": 989172}, {"filename": "/simdisk/.rockbox/langs/finnish.lng", "start": 989172, "end": 1023688}, {"filename": "/simdisk/.rockbox/langs/francais.lng", "start": 1023688, "end": 1065453}, {"filename": "/simdisk/.rockbox/langs/galego.lng", "start": 1065453, "end": 1100420}, {"filename": "/simdisk/.rockbox/langs/greek.lng", "start": 1100420, "end": 1146213}, {"filename": "/simdisk/.rockbox/langs/hebrew.lng", "start": 1146213, "end": 1183113}, {"filename": "/simdisk/.rockbox/langs/hindi.lng", "start": 1183113, "end": 1219148}, {"filename": "/simdisk/.rockbox/langs/hrvatski.lng", "start": 1219148, "end": 1254186}, {"filename": "/simdisk/.rockbox/langs/islenska.lng", "start": 1254186, "end": 1287549}, {"filename": "/simdisk/.rockbox/langs/italiano.lng", "start": 1287549, "end": 1325930}, {"filename": "/simdisk/.rockbox/langs/japanese.lng", "start": 1325930, "end": 1373601}, {"filename": "/simdisk/.rockbox/langs/korean.lng", "start": 1373601, "end": 1409657}, {"filename": "/simdisk/.rockbox/langs/latviesu.lng", "start": 1409657, "end": 1447138}, {"filename": "/simdisk/.rockbox/langs/lietuviu.lng", "start": 1447138, "end": 1481777}, {"filename": "/simdisk/.rockbox/langs/magyar.lng", "start": 1481777, "end": 1519520}, {"filename": "/simdisk/.rockbox/langs/moldoveneste.lng", "start": 1519520, "end": 1555565}, {"filename": "/simdisk/.rockbox/langs/nederlands.lng", "start": 1555565, "end": 1593287}, {"filename": "/simdisk/.rockbox/langs/norsk-nynorsk.lng", "start": 1593287, "end": 1626794}, {"filename": "/simdisk/.rockbox/langs/norsk.lng", "start": 1626794, "end": 1660548}, {"filename": "/simdisk/.rockbox/langs/polski.lng", "start": 1660548, "end": 1700835}, {"filename": "/simdisk/.rockbox/langs/portugues-brasileiro.lng", "start": 1700835, "end": 1740317}, {"filename": "/simdisk/.rockbox/langs/portugues.lng", "start": 1740317, "end": 1775326}, {"filename": "/simdisk/.rockbox/langs/romaneste.lng", "start": 1775326, "end": 1811370}, {"filename": "/simdisk/.rockbox/langs/russian.lng", "start": 1811370, "end": 1859162}, {"filename": "/simdisk/.rockbox/langs/slovak.lng", "start": 1859162, "end": 1895559}, {"filename": "/simdisk/.rockbox/langs/slovenscina.lng", "start": 1895559, "end": 1929051}, {"filename": "/simdisk/.rockbox/langs/srpski.lng", "start": 1929051, "end": 1975341}, {"filename": "/simdisk/.rockbox/langs/svenska.lng", "start": 1975341, "end": 2011077}, {"filename": "/simdisk/.rockbox/langs/tagalog.lng", "start": 2011077, "end": 2044733}, {"filename": "/simdisk/.rockbox/langs/thai.lng", "start": 2044733, "end": 2089774}, {"filename": "/simdisk/.rockbox/langs/turkce.lng", "start": 2089774, "end": 2126000}, {"filename": "/simdisk/.rockbox/langs/ukrainian.lng", "start": 2126000, "end": 2173538}, {"filename": "/simdisk/.rockbox/langs/vietnamese.lng", "start": 2173538, "end": 2212414}, {"filename": "/simdisk/.rockbox/langs/vlaams.lng", "start": 2212414, "end": 2247012}, {"filename": "/simdisk/.rockbox/langs/voicestrings.zip", "start": 2247012, "end": 3088999}, {"filename": "/simdisk/.rockbox/langs/walon.lng", "start": 3088999, "end": 3124066}, {"filename": "/simdisk/.rockbox/rockbox-info.txt", "start": 3124066, "end": 3125079}, {"filename": "/simdisk/.rockbox/tagnavi.config", "start": 3125079, "end": 3133988}, {"filename": "/simdisk/.rockbox/talkclips.ignore", "start": 3133988, "end": 3133988}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.cfg", "start": 3133988, "end": 3134975}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.options", "start": 3134975, "end": 3141211}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.preferences", "start": 3141211, "end": 3144035}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.cfg", "start": 3144035, "end": 3145549}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.options", "start": 3145549, "end": 3152920}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.preferences", "start": 3152920, "end": 3156679}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.cfg", "start": 3156679, "end": 3158198}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.options", "start": 3158198, "end": 3165571}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.preferences", "start": 3165571, "end": 3169331}, {"filename": "/simdisk/.rockbox/themes/rockbox_default_icons.cfg", "start": 3169331, "end": 3169473}, {"filename": "/simdisk/.rockbox/themes/rockbox_failsafe.cfg", "start": 3169473, "end": 3169849}, {"filename": "/simdisk/.rockbox/themes/scrim.cfg", "start": 3169849, "end": 3170525}, {"filename": "/simdisk/.rockbox/themes/scrim.options", "start": 3170525, "end": 3172371}, {"filename": "/simdisk/.rockbox/themes/scrim.preferences", "start": 3172371, "end": 3174042}, {"filename": "/simdisk/.rockbox/themes/scrim_p.cfg", "start": 3174042, "end": 3174724}, {"filename": "/simdisk/.rockbox/trim.config", "start": 3174724, "end": 3176791}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.fms", "start": 3176791, "end": 3183644}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.sbs", "start": 3183644, "end": 3223365}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.wps", "start": 3223365, "end": 3239208}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery.bmp", "start": 3239208, "end": 3248062}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging.bmp", "start": 3248062, "end": 3256916}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging_dark.bmp", "start": 3256916, "end": 3265770}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_dark.bmp", "start": 3265770, "end": 3274624}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/dial_light.bmp", "start": 3274624, "end": 3274718}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/dial_needle.bmp", "start": 3274718, "end": 3274872}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/nocover.bmp", "start": 3274872, "end": 3355182}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/nocover_turned.bmp", "start": 3355182, "end": 3455700}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/repeat.bmp", "start": 3455700, "end": 3461834}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/scrubber.bmp", "start": 3461834, "end": 3461948}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/shuffle.bmp", "start": 3461948, "end": 3463522}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.fms", "start": 3463522, "end": 3471866}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.sbs", "start": 3471866, "end": 3515414}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.wps", "start": 3515414, "end": 3533978}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery.bmp", "start": 3533978, "end": 3542832}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery_charging.bmp", "start": 3542832, "end": 3551686}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/dial_light.bmp", "start": 3551686, "end": 3551780}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/dial_needle.bmp", "start": 3551780, "end": 3551934}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/nocover.bmp", "start": 3551934, "end": 3632244}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/nocover_turned.bmp", "start": 3632244, "end": 3732762}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/repeat.bmp", "start": 3732762, "end": 3738896}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/scrubber.bmp", "start": 3738896, "end": 3739010}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/shuffle.bmp", "start": 3739010, "end": 3740584}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.fms", "start": 3740584, "end": 3748953}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.sbs", "start": 3748953, "end": 3792595}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.wps", "start": 3792595, "end": 3811286}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery.bmp", "start": 3811286, "end": 3820140}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery_charging.bmp", "start": 3820140, "end": 3828994}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/dial_light.bmp", "start": 3828994, "end": 3829088}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/dial_needle.bmp", "start": 3829088, "end": 3829242}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/nocover.bmp", "start": 3829242, "end": 3909552}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/nocover_turned.bmp", "start": 3909552, "end": 4010070}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/repeat.bmp", "start": 4010070, "end": 4016204}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/scrubber.bmp", "start": 4016204, "end": 4016318}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/shuffle.bmp", "start": 4016318, "end": 4017892}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.fms", "start": 4017892, "end": 4018024}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.sbs", "start": 4018024, "end": 4018156}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wps", "start": 4018156, "end": 4018288}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wrs", "start": 4018288, "end": 4018420}, {"filename": "/simdisk/.rockbox/wps/scrim.fms", "start": 4018420, "end": 4032184}, {"filename": "/simdisk/.rockbox/wps/scrim.sbs", "start": 4032184, "end": 4055695}, {"filename": "/simdisk/.rockbox/wps/scrim.wps", "start": 4055695, "end": 4059440}, {"filename": "/simdisk/.rockbox/wps/scrim/dial_needle.bmp", "start": 4059440, "end": 4059766}, {"filename": "/simdisk/.rockbox/wps/scrim/volband.bmp", "start": 4059766, "end": 4064140}, {"filename": "/simdisk/.rockbox/wps/scrim/volfill.bmp", "start": 4064140, "end": 4068514}, {"filename": "/simdisk/.rockbox/wps/scrim_p.fms", "start": 4068514, "end": 4082280}, {"filename": "/simdisk/.rockbox/wps/scrim_p.wps", "start": 4082280, "end": 4085074}, {"filename": "/simdisk/.rockbox/wps/scrim_p/dial_needle.bmp", "start": 4085074, "end": 4085400}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volband.bmp", "start": 4085400, "end": 4089774}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volfill.bmp", "start": 4089774, "end": 4094148}], "remote_package_size": 4094148});

  })();
