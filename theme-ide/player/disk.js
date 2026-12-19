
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
    loadPackage({"files": [{"filename": "/simdisk/.rockbox/bookmark.ignore", "start": 0, "end": 0}, {"filename": "/simdisk/.rockbox/codepages/932.cp", "start": 0, "end": 65536}, {"filename": "/simdisk/.rockbox/codepages/936.cp", "start": 65536, "end": 131072}, {"filename": "/simdisk/.rockbox/codepages/949.cp", "start": 131072, "end": 196608}, {"filename": "/simdisk/.rockbox/codepages/950.cp", "start": 196608, "end": 262144}, {"filename": "/simdisk/.rockbox/codepages/iso.cp", "start": 262144, "end": 264448}, {"filename": "/simdisk/.rockbox/database.ignore", "start": 264448, "end": 264448}, {"filename": "/simdisk/.rockbox/default-config.cfg", "start": 264448, "end": 265331}, {"filename": "/simdisk/.rockbox/docs/COPYING.txt", "start": 265331, "end": 280458}, {"filename": "/simdisk/.rockbox/docs/LICENSES.txt", "start": 280458, "end": 311828}, {"filename": "/simdisk/.rockbox/docs/sample.colours", "start": 311828, "end": 311910}, {"filename": "/simdisk/.rockbox/docs/sample.icons", "start": 311910, "end": 312139}, {"filename": "/simdisk/.rockbox/docs/settings-help.txt", "start": 312139, "end": 420171}, {"filename": "/simdisk/.rockbox/icons/line_in.png", "start": 420171, "end": 423787}, {"filename": "/simdisk/.rockbox/icons/tango_icons.16x16.bmp", "start": 423787, "end": 456677}, {"filename": "/simdisk/.rockbox/icons/tango_icons_viewers.16x16.bmp", "start": 456677, "end": 468063}, {"filename": "/simdisk/.rockbox/icons/viewers.6x8x16.bmp", "start": 468063, "end": 470197}, {"filename": "/simdisk/.rockbox/langs/InvalidVoice_english.talk", "start": 470197, "end": 474313}, {"filename": "/simdisk/.rockbox/langs/arabic.lng", "start": 474313, "end": 508356}, {"filename": "/simdisk/.rockbox/langs/basque.lng", "start": 508356, "end": 540719}, {"filename": "/simdisk/.rockbox/langs/bulgarian.lng", "start": 540719, "end": 588202}, {"filename": "/simdisk/.rockbox/langs/catala.lng", "start": 588202, "end": 621416}, {"filename": "/simdisk/.rockbox/langs/chinese-simp.lng", "start": 621416, "end": 653479}, {"filename": "/simdisk/.rockbox/langs/chinese-trad.lng", "start": 653479, "end": 685562}, {"filename": "/simdisk/.rockbox/langs/czech.lng", "start": 685562, "end": 719538}, {"filename": "/simdisk/.rockbox/langs/dansk.lng", "start": 719538, "end": 751577}, {"filename": "/simdisk/.rockbox/langs/deutsch.lng", "start": 751577, "end": 788205}, {"filename": "/simdisk/.rockbox/langs/eesti.lng", "start": 788205, "end": 820008}, {"filename": "/simdisk/.rockbox/langs/english-us.lng", "start": 820008, "end": 851090}, {"filename": "/simdisk/.rockbox/langs/english.lng", "start": 851090, "end": 882210}, {"filename": "/simdisk/.rockbox/langs/espanol.lng", "start": 882210, "end": 921407}, {"filename": "/simdisk/.rockbox/langs/esperanto.lng", "start": 921407, "end": 953251}, {"filename": "/simdisk/.rockbox/langs/finnish.lng", "start": 953251, "end": 986074}, {"filename": "/simdisk/.rockbox/langs/francais.lng", "start": 986074, "end": 1025815}, {"filename": "/simdisk/.rockbox/langs/galego.lng", "start": 1025815, "end": 1059091}, {"filename": "/simdisk/.rockbox/langs/greek.lng", "start": 1059091, "end": 1103185}, {"filename": "/simdisk/.rockbox/langs/hebrew.lng", "start": 1103185, "end": 1138396}, {"filename": "/simdisk/.rockbox/langs/hindi.lng", "start": 1138396, "end": 1172757}, {"filename": "/simdisk/.rockbox/langs/hrvatski.lng", "start": 1172757, "end": 1206108}, {"filename": "/simdisk/.rockbox/langs/islenska.lng", "start": 1206108, "end": 1237796}, {"filename": "/simdisk/.rockbox/langs/italiano.lng", "start": 1237796, "end": 1274312}, {"filename": "/simdisk/.rockbox/langs/japanese.lng", "start": 1274312, "end": 1319844}, {"filename": "/simdisk/.rockbox/langs/korean.lng", "start": 1319844, "end": 1354208}, {"filename": "/simdisk/.rockbox/langs/latviesu.lng", "start": 1354208, "end": 1389997}, {"filename": "/simdisk/.rockbox/langs/lietuviu.lng", "start": 1389997, "end": 1422941}, {"filename": "/simdisk/.rockbox/langs/magyar.lng", "start": 1422941, "end": 1458992}, {"filename": "/simdisk/.rockbox/langs/moldoveneste.lng", "start": 1458992, "end": 1493343}, {"filename": "/simdisk/.rockbox/langs/nederlands.lng", "start": 1493343, "end": 1529168}, {"filename": "/simdisk/.rockbox/langs/norsk-nynorsk.lng", "start": 1529168, "end": 1560980}, {"filename": "/simdisk/.rockbox/langs/norsk.lng", "start": 1560980, "end": 1593041}, {"filename": "/simdisk/.rockbox/langs/polski.lng", "start": 1593041, "end": 1631335}, {"filename": "/simdisk/.rockbox/langs/portugues-brasileiro.lng", "start": 1631335, "end": 1668873}, {"filename": "/simdisk/.rockbox/langs/portugues.lng", "start": 1668873, "end": 1702188}, {"filename": "/simdisk/.rockbox/langs/romaneste.lng", "start": 1702188, "end": 1736538}, {"filename": "/simdisk/.rockbox/langs/russian.lng", "start": 1736538, "end": 1782638}, {"filename": "/simdisk/.rockbox/langs/slovak.lng", "start": 1782638, "end": 1817343}, {"filename": "/simdisk/.rockbox/langs/slovenscina.lng", "start": 1817343, "end": 1849146}, {"filename": "/simdisk/.rockbox/langs/srpski.lng", "start": 1849146, "end": 1893744}, {"filename": "/simdisk/.rockbox/langs/svenska.lng", "start": 1893744, "end": 1927640}, {"filename": "/simdisk/.rockbox/langs/tagalog.lng", "start": 1927640, "end": 1959607}, {"filename": "/simdisk/.rockbox/langs/thai.lng", "start": 1959607, "end": 2002959}, {"filename": "/simdisk/.rockbox/langs/turkce.lng", "start": 2002959, "end": 2037493}, {"filename": "/simdisk/.rockbox/langs/ukrainian.lng", "start": 2037493, "end": 2083339}, {"filename": "/simdisk/.rockbox/langs/vietnamese.lng", "start": 2083339, "end": 2120523}, {"filename": "/simdisk/.rockbox/langs/vlaams.lng", "start": 2120523, "end": 2153427}, {"filename": "/simdisk/.rockbox/langs/voicestrings.zip", "start": 2153427, "end": 2960215}, {"filename": "/simdisk/.rockbox/langs/walon.lng", "start": 2960215, "end": 2993593}, {"filename": "/simdisk/.rockbox/rockbox-info.txt", "start": 2993593, "end": 2994606}, {"filename": "/simdisk/.rockbox/tagnavi.config", "start": 2994606, "end": 3003515}, {"filename": "/simdisk/.rockbox/talkclips.ignore", "start": 3003515, "end": 3003515}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.cfg", "start": 3003515, "end": 3004502}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.options", "start": 3004502, "end": 3010738}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.preferences", "start": 3010738, "end": 3013562}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.cfg", "start": 3013562, "end": 3015076}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.options", "start": 3015076, "end": 3022447}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.preferences", "start": 3022447, "end": 3026206}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.cfg", "start": 3026206, "end": 3027725}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.options", "start": 3027725, "end": 3035098}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.preferences", "start": 3035098, "end": 3038858}, {"filename": "/simdisk/.rockbox/themes/rockbox_default_icons.cfg", "start": 3038858, "end": 3039000}, {"filename": "/simdisk/.rockbox/themes/rockbox_failsafe.cfg", "start": 3039000, "end": 3039376}, {"filename": "/simdisk/.rockbox/themes/scrim.cfg", "start": 3039376, "end": 3040052}, {"filename": "/simdisk/.rockbox/themes/scrim.options", "start": 3040052, "end": 3041898}, {"filename": "/simdisk/.rockbox/themes/scrim.preferences", "start": 3041898, "end": 3043569}, {"filename": "/simdisk/.rockbox/themes/scrim_p.cfg", "start": 3043569, "end": 3044251}, {"filename": "/simdisk/.rockbox/trim.config", "start": 3044251, "end": 3046318}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.fms", "start": 3046318, "end": 3053171}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.sbs", "start": 3053171, "end": 3092543}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.wps", "start": 3092543, "end": 3108385}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery.bmp", "start": 3108385, "end": 3117239}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging.bmp", "start": 3117239, "end": 3126093}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging_dark.bmp", "start": 3126093, "end": 3134947}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_dark.bmp", "start": 3134947, "end": 3143801}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/dial_light.bmp", "start": 3143801, "end": 3143895}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/dial_needle.bmp", "start": 3143895, "end": 3144049}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/nocover.bmp", "start": 3144049, "end": 3224359}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/nocover_turned.bmp", "start": 3224359, "end": 3324877}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/repeat.bmp", "start": 3324877, "end": 3331011}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/scrubber.bmp", "start": 3331011, "end": 3331125}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/shuffle.bmp", "start": 3331125, "end": 3332699}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.fms", "start": 3332699, "end": 3341043}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.sbs", "start": 3341043, "end": 3384040}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.wps", "start": 3384040, "end": 3402603}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery.bmp", "start": 3402603, "end": 3411457}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery_charging.bmp", "start": 3411457, "end": 3420311}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/dial_light.bmp", "start": 3420311, "end": 3420405}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/dial_needle.bmp", "start": 3420405, "end": 3420559}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/nocover.bmp", "start": 3420559, "end": 3500869}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/nocover_turned.bmp", "start": 3500869, "end": 3601387}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/repeat.bmp", "start": 3601387, "end": 3607521}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/scrubber.bmp", "start": 3607521, "end": 3607635}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/shuffle.bmp", "start": 3607635, "end": 3609209}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.fms", "start": 3609209, "end": 3617578}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.sbs", "start": 3617578, "end": 3660667}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.wps", "start": 3660667, "end": 3679357}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery.bmp", "start": 3679357, "end": 3688211}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery_charging.bmp", "start": 3688211, "end": 3697065}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/dial_light.bmp", "start": 3697065, "end": 3697159}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/dial_needle.bmp", "start": 3697159, "end": 3697313}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/nocover.bmp", "start": 3697313, "end": 3777623}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/nocover_turned.bmp", "start": 3777623, "end": 3878141}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/repeat.bmp", "start": 3878141, "end": 3884275}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/scrubber.bmp", "start": 3884275, "end": 3884389}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/shuffle.bmp", "start": 3884389, "end": 3885963}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.fms", "start": 3885963, "end": 3886095}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.sbs", "start": 3886095, "end": 3886227}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wps", "start": 3886227, "end": 3886359}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wrs", "start": 3886359, "end": 3886491}, {"filename": "/simdisk/.rockbox/wps/scrim.fms", "start": 3886491, "end": 3900255}, {"filename": "/simdisk/.rockbox/wps/scrim.sbs", "start": 3900255, "end": 3923070}, {"filename": "/simdisk/.rockbox/wps/scrim.wps", "start": 3923070, "end": 3926625}, {"filename": "/simdisk/.rockbox/wps/scrim/dial_needle.bmp", "start": 3926625, "end": 3926951}, {"filename": "/simdisk/.rockbox/wps/scrim/volband.bmp", "start": 3926951, "end": 3931325}, {"filename": "/simdisk/.rockbox/wps/scrim/volfill.bmp", "start": 3931325, "end": 3935699}, {"filename": "/simdisk/.rockbox/wps/scrim_p.fms", "start": 3935699, "end": 3949465}, {"filename": "/simdisk/.rockbox/wps/scrim_p.wps", "start": 3949465, "end": 3952085}, {"filename": "/simdisk/.rockbox/wps/scrim_p/dial_needle.bmp", "start": 3952085, "end": 3952411}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volband.bmp", "start": 3952411, "end": 3956785}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volfill.bmp", "start": 3956785, "end": 3961159}], "remote_package_size": 3961159});

  })();
