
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
    loadPackage({"files": [{"filename": "/simdisk/.rockbox/bookmark.ignore", "start": 0, "end": 0}, {"filename": "/simdisk/.rockbox/codepages/932.cp", "start": 0, "end": 65536}, {"filename": "/simdisk/.rockbox/codepages/936.cp", "start": 65536, "end": 131072}, {"filename": "/simdisk/.rockbox/codepages/949.cp", "start": 131072, "end": 196608}, {"filename": "/simdisk/.rockbox/codepages/950.cp", "start": 196608, "end": 262144}, {"filename": "/simdisk/.rockbox/codepages/iso.cp", "start": 262144, "end": 264448}, {"filename": "/simdisk/.rockbox/database.ignore", "start": 264448, "end": 264448}, {"filename": "/simdisk/.rockbox/default-config.cfg", "start": 264448, "end": 265320}, {"filename": "/simdisk/.rockbox/docs/COPYING.txt", "start": 265320, "end": 280447}, {"filename": "/simdisk/.rockbox/docs/LICENSES.txt", "start": 280447, "end": 294628}, {"filename": "/simdisk/.rockbox/docs/sample.colours", "start": 294628, "end": 294710}, {"filename": "/simdisk/.rockbox/docs/sample.icons", "start": 294710, "end": 294939}, {"filename": "/simdisk/.rockbox/docs/settings-help.txt", "start": 294939, "end": 392491}, {"filename": "/simdisk/.rockbox/icons/line_in.png", "start": 392491, "end": 396107}, {"filename": "/simdisk/.rockbox/icons/tango_icons.16x16.bmp", "start": 396107, "end": 428997}, {"filename": "/simdisk/.rockbox/icons/tango_icons_viewers.16x16.bmp", "start": 428997, "end": 440383}, {"filename": "/simdisk/.rockbox/icons/viewers.6x8x16.bmp", "start": 440383, "end": 442517}, {"filename": "/simdisk/.rockbox/langs/InvalidVoice_english.talk", "start": 442517, "end": 446633}, {"filename": "/simdisk/.rockbox/langs/arabic.lng", "start": 446633, "end": 478877}, {"filename": "/simdisk/.rockbox/langs/basque.lng", "start": 478877, "end": 509441}, {"filename": "/simdisk/.rockbox/langs/bulgarian.lng", "start": 509441, "end": 555166}, {"filename": "/simdisk/.rockbox/langs/catala.lng", "start": 555166, "end": 586581}, {"filename": "/simdisk/.rockbox/langs/chinese-simp.lng", "start": 586581, "end": 616846}, {"filename": "/simdisk/.rockbox/langs/chinese-trad.lng", "start": 616846, "end": 647130}, {"filename": "/simdisk/.rockbox/langs/czech.lng", "start": 647130, "end": 679307}, {"filename": "/simdisk/.rockbox/langs/dansk.lng", "start": 679307, "end": 709547}, {"filename": "/simdisk/.rockbox/langs/deutsch.lng", "start": 709547, "end": 744186}, {"filename": "/simdisk/.rockbox/langs/eesti.lng", "start": 744186, "end": 774190}, {"filename": "/simdisk/.rockbox/langs/english-us.lng", "start": 774190, "end": 803484}, {"filename": "/simdisk/.rockbox/langs/english.lng", "start": 803484, "end": 832805}, {"filename": "/simdisk/.rockbox/langs/espanol.lng", "start": 832805, "end": 869963}, {"filename": "/simdisk/.rockbox/langs/esperanto.lng", "start": 869963, "end": 900008}, {"filename": "/simdisk/.rockbox/langs/finnish.lng", "start": 900008, "end": 931032}, {"filename": "/simdisk/.rockbox/langs/francais.lng", "start": 931032, "end": 968664}, {"filename": "/simdisk/.rockbox/langs/galego.lng", "start": 968664, "end": 1000141}, {"filename": "/simdisk/.rockbox/langs/greek.lng", "start": 1000141, "end": 1042483}, {"filename": "/simdisk/.rockbox/langs/hebrew.lng", "start": 1042483, "end": 1075895}, {"filename": "/simdisk/.rockbox/langs/hindi.lng", "start": 1075895, "end": 1108457}, {"filename": "/simdisk/.rockbox/langs/hrvatski.lng", "start": 1108457, "end": 1140009}, {"filename": "/simdisk/.rockbox/langs/islenska.lng", "start": 1140009, "end": 1169898}, {"filename": "/simdisk/.rockbox/langs/italiano.lng", "start": 1169898, "end": 1204414}, {"filename": "/simdisk/.rockbox/langs/japanese.lng", "start": 1204414, "end": 1247524}, {"filename": "/simdisk/.rockbox/langs/korean.lng", "start": 1247524, "end": 1280083}, {"filename": "/simdisk/.rockbox/langs/latviesu.lng", "start": 1280083, "end": 1314083}, {"filename": "/simdisk/.rockbox/langs/lietuviu.lng", "start": 1314083, "end": 1345228}, {"filename": "/simdisk/.rockbox/langs/magyar.lng", "start": 1345228, "end": 1379485}, {"filename": "/simdisk/.rockbox/langs/moldoveneste.lng", "start": 1379485, "end": 1412045}, {"filename": "/simdisk/.rockbox/langs/nederlands.lng", "start": 1412045, "end": 1445916}, {"filename": "/simdisk/.rockbox/langs/norsk-nynorsk.lng", "start": 1445916, "end": 1475929}, {"filename": "/simdisk/.rockbox/langs/norsk.lng", "start": 1475929, "end": 1506191}, {"filename": "/simdisk/.rockbox/langs/polski.lng", "start": 1506191, "end": 1542443}, {"filename": "/simdisk/.rockbox/langs/portugues-brasileiro.lng", "start": 1542443, "end": 1577978}, {"filename": "/simdisk/.rockbox/langs/portugues.lng", "start": 1577978, "end": 1609494}, {"filename": "/simdisk/.rockbox/langs/romaneste.lng", "start": 1609494, "end": 1642053}, {"filename": "/simdisk/.rockbox/langs/russian.lng", "start": 1642053, "end": 1686388}, {"filename": "/simdisk/.rockbox/langs/slovak.lng", "start": 1686388, "end": 1719298}, {"filename": "/simdisk/.rockbox/langs/slovenscina.lng", "start": 1719298, "end": 1749302}, {"filename": "/simdisk/.rockbox/langs/srpski.lng", "start": 1749302, "end": 1792141}, {"filename": "/simdisk/.rockbox/langs/svenska.lng", "start": 1792141, "end": 1824114}, {"filename": "/simdisk/.rockbox/langs/tagalog.lng", "start": 1824114, "end": 1854282}, {"filename": "/simdisk/.rockbox/langs/thai.lng", "start": 1854282, "end": 1895835}, {"filename": "/simdisk/.rockbox/langs/turkce.lng", "start": 1895835, "end": 1928580}, {"filename": "/simdisk/.rockbox/langs/ukrainian.lng", "start": 1928580, "end": 1972680}, {"filename": "/simdisk/.rockbox/langs/vietnamese.lng", "start": 1972680, "end": 2008072}, {"filename": "/simdisk/.rockbox/langs/vlaams.lng", "start": 2008072, "end": 2039177}, {"filename": "/simdisk/.rockbox/langs/voicestrings.zip", "start": 2039177, "end": 2815618}, {"filename": "/simdisk/.rockbox/langs/walon.lng", "start": 2815618, "end": 2847197}, {"filename": "/simdisk/.rockbox/rockbox-info.txt", "start": 2847197, "end": 2848194}, {"filename": "/simdisk/.rockbox/tagnavi.config", "start": 2848194, "end": 2857322}, {"filename": "/simdisk/.rockbox/talkclips.ignore", "start": 2857322, "end": 2857322}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.cfg", "start": 2857322, "end": 2858168}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.options", "start": 2858168, "end": 2864070}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.preferences", "start": 2864070, "end": 2866708}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.cfg", "start": 2866708, "end": 2868076}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.options", "start": 2868076, "end": 2875113}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.preferences", "start": 2875113, "end": 2878686}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.cfg", "start": 2878686, "end": 2880058}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.options", "start": 2880058, "end": 2887097}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.preferences", "start": 2887097, "end": 2890671}, {"filename": "/simdisk/.rockbox/themes/rockbox_default_icons.cfg", "start": 2890671, "end": 2890813}, {"filename": "/simdisk/.rockbox/themes/rockbox_failsafe.cfg", "start": 2890813, "end": 2891189}, {"filename": "/simdisk/.rockbox/themes/scrim.cfg", "start": 2891189, "end": 2891833}, {"filename": "/simdisk/.rockbox/themes/scrim.options", "start": 2891833, "end": 2893679}, {"filename": "/simdisk/.rockbox/themes/scrim.preferences", "start": 2893679, "end": 2895350}, {"filename": "/simdisk/.rockbox/themes/scrim_p.cfg", "start": 2895350, "end": 2895998}, {"filename": "/simdisk/.rockbox/trim.config", "start": 2895998, "end": 2898059}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.sbs", "start": 2898059, "end": 2915590}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.wps", "start": 2915590, "end": 2931112}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery.bmp", "start": 2931112, "end": 2939966}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging.bmp", "start": 2939966, "end": 2948820}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging_dark.bmp", "start": 2948820, "end": 2957674}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_dark.bmp", "start": 2957674, "end": 2966528}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/repeat.bmp", "start": 2966528, "end": 2972662}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/scrubber.bmp", "start": 2972662, "end": 2972776}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/shuffle.bmp", "start": 2972776, "end": 2974350}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.sbs", "start": 2974350, "end": 2993530}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.wps", "start": 2993530, "end": 3011771}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery.bmp", "start": 3011771, "end": 3020625}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery_charging.bmp", "start": 3020625, "end": 3029479}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/repeat.bmp", "start": 3029479, "end": 3035613}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/scrubber.bmp", "start": 3035613, "end": 3035727}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/shuffle.bmp", "start": 3035727, "end": 3037301}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.sbs", "start": 3037301, "end": 3056511}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.wps", "start": 3056511, "end": 3074878}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery.bmp", "start": 3074878, "end": 3083732}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery_charging.bmp", "start": 3083732, "end": 3092586}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/repeat.bmp", "start": 3092586, "end": 3098720}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/scrubber.bmp", "start": 3098720, "end": 3098834}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/shuffle.bmp", "start": 3098834, "end": 3100408}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.fms", "start": 3100408, "end": 3100540}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.sbs", "start": 3100540, "end": 3100672}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wps", "start": 3100672, "end": 3100804}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wrs", "start": 3100804, "end": 3100936}, {"filename": "/simdisk/.rockbox/wps/scrim.sbs", "start": 3100936, "end": 3120417}, {"filename": "/simdisk/.rockbox/wps/scrim.wps", "start": 3120417, "end": 3123932}, {"filename": "/simdisk/.rockbox/wps/scrim/volband.bmp", "start": 3123932, "end": 3128306}, {"filename": "/simdisk/.rockbox/wps/scrim/volfill.bmp", "start": 3128306, "end": 3132680}, {"filename": "/simdisk/.rockbox/wps/scrim_p.wps", "start": 3132680, "end": 3135300}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volband.bmp", "start": 3135300, "end": 3139674}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volfill.bmp", "start": 3139674, "end": 3144048}], "remote_package_size": 3144048});

  })();
