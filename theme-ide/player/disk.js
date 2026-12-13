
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
    loadPackage({"files": [{"filename": "/simdisk/.rockbox/bookmark.ignore", "start": 0, "end": 0}, {"filename": "/simdisk/.rockbox/codepages/932.cp", "start": 0, "end": 65536}, {"filename": "/simdisk/.rockbox/codepages/936.cp", "start": 65536, "end": 131072}, {"filename": "/simdisk/.rockbox/codepages/949.cp", "start": 131072, "end": 196608}, {"filename": "/simdisk/.rockbox/codepages/950.cp", "start": 196608, "end": 262144}, {"filename": "/simdisk/.rockbox/codepages/iso.cp", "start": 262144, "end": 264448}, {"filename": "/simdisk/.rockbox/database.ignore", "start": 264448, "end": 264448}, {"filename": "/simdisk/.rockbox/default-config.cfg", "start": 264448, "end": 265320}, {"filename": "/simdisk/.rockbox/docs/COPYING.txt", "start": 265320, "end": 280447}, {"filename": "/simdisk/.rockbox/docs/LICENSES.txt", "start": 280447, "end": 309507}, {"filename": "/simdisk/.rockbox/docs/sample.colours", "start": 309507, "end": 309589}, {"filename": "/simdisk/.rockbox/docs/sample.icons", "start": 309589, "end": 309818}, {"filename": "/simdisk/.rockbox/docs/settings-help.txt", "start": 309818, "end": 414532}, {"filename": "/simdisk/.rockbox/icons/line_in.png", "start": 414532, "end": 418148}, {"filename": "/simdisk/.rockbox/icons/tango_icons.16x16.bmp", "start": 418148, "end": 451038}, {"filename": "/simdisk/.rockbox/icons/tango_icons_viewers.16x16.bmp", "start": 451038, "end": 462424}, {"filename": "/simdisk/.rockbox/icons/viewers.6x8x16.bmp", "start": 462424, "end": 464558}, {"filename": "/simdisk/.rockbox/langs/InvalidVoice_english.talk", "start": 464558, "end": 468674}, {"filename": "/simdisk/.rockbox/langs/arabic.lng", "start": 468674, "end": 502221}, {"filename": "/simdisk/.rockbox/langs/basque.lng", "start": 502221, "end": 534088}, {"filename": "/simdisk/.rockbox/langs/bulgarian.lng", "start": 534088, "end": 581116}, {"filename": "/simdisk/.rockbox/langs/catala.lng", "start": 581116, "end": 613834}, {"filename": "/simdisk/.rockbox/langs/chinese-simp.lng", "start": 613834, "end": 645424}, {"filename": "/simdisk/.rockbox/langs/chinese-trad.lng", "start": 645424, "end": 677011}, {"filename": "/simdisk/.rockbox/langs/czech.lng", "start": 677011, "end": 710491}, {"filename": "/simdisk/.rockbox/langs/dansk.lng", "start": 710491, "end": 742034}, {"filename": "/simdisk/.rockbox/langs/deutsch.lng", "start": 742034, "end": 778122}, {"filename": "/simdisk/.rockbox/langs/eesti.lng", "start": 778122, "end": 809429}, {"filename": "/simdisk/.rockbox/langs/english-us.lng", "start": 809429, "end": 840025}, {"filename": "/simdisk/.rockbox/langs/english.lng", "start": 840025, "end": 870649}, {"filename": "/simdisk/.rockbox/langs/espanol.lng", "start": 870649, "end": 909286}, {"filename": "/simdisk/.rockbox/langs/esperanto.lng", "start": 909286, "end": 940634}, {"filename": "/simdisk/.rockbox/langs/finnish.lng", "start": 940634, "end": 972961}, {"filename": "/simdisk/.rockbox/langs/francais.lng", "start": 972961, "end": 1012098}, {"filename": "/simdisk/.rockbox/langs/galego.lng", "start": 1012098, "end": 1044878}, {"filename": "/simdisk/.rockbox/langs/greek.lng", "start": 1044878, "end": 1088523}, {"filename": "/simdisk/.rockbox/langs/hebrew.lng", "start": 1088523, "end": 1123238}, {"filename": "/simdisk/.rockbox/langs/hindi.lng", "start": 1123238, "end": 1157103}, {"filename": "/simdisk/.rockbox/langs/hrvatski.lng", "start": 1157103, "end": 1189958}, {"filename": "/simdisk/.rockbox/langs/islenska.lng", "start": 1189958, "end": 1221150}, {"filename": "/simdisk/.rockbox/langs/italiano.lng", "start": 1221150, "end": 1257110}, {"filename": "/simdisk/.rockbox/langs/japanese.lng", "start": 1257110, "end": 1302044}, {"filename": "/simdisk/.rockbox/langs/korean.lng", "start": 1302044, "end": 1335906}, {"filename": "/simdisk/.rockbox/langs/latviesu.lng", "start": 1335906, "end": 1371209}, {"filename": "/simdisk/.rockbox/langs/lietuviu.lng", "start": 1371209, "end": 1403657}, {"filename": "/simdisk/.rockbox/langs/magyar.lng", "start": 1403657, "end": 1439217}, {"filename": "/simdisk/.rockbox/langs/moldoveneste.lng", "start": 1439217, "end": 1473080}, {"filename": "/simdisk/.rockbox/langs/nederlands.lng", "start": 1473080, "end": 1508355}, {"filename": "/simdisk/.rockbox/langs/norsk-nynorsk.lng", "start": 1508355, "end": 1539671}, {"filename": "/simdisk/.rockbox/langs/norsk.lng", "start": 1539671, "end": 1571236}, {"filename": "/simdisk/.rockbox/langs/polski.lng", "start": 1571236, "end": 1608941}, {"filename": "/simdisk/.rockbox/langs/portugues-brasileiro.lng", "start": 1608941, "end": 1645919}, {"filename": "/simdisk/.rockbox/langs/portugues.lng", "start": 1645919, "end": 1678738}, {"filename": "/simdisk/.rockbox/langs/romaneste.lng", "start": 1678738, "end": 1712600}, {"filename": "/simdisk/.rockbox/langs/russian.lng", "start": 1712600, "end": 1758238}, {"filename": "/simdisk/.rockbox/langs/slovak.lng", "start": 1758238, "end": 1792451}, {"filename": "/simdisk/.rockbox/langs/slovenscina.lng", "start": 1792451, "end": 1823758}, {"filename": "/simdisk/.rockbox/langs/srpski.lng", "start": 1823758, "end": 1867900}, {"filename": "/simdisk/.rockbox/langs/svenska.lng", "start": 1867900, "end": 1901245}, {"filename": "/simdisk/.rockbox/langs/tagalog.lng", "start": 1901245, "end": 1932716}, {"filename": "/simdisk/.rockbox/langs/thai.lng", "start": 1932716, "end": 1975572}, {"filename": "/simdisk/.rockbox/langs/turkce.lng", "start": 1975572, "end": 2009620}, {"filename": "/simdisk/.rockbox/langs/ukrainian.lng", "start": 2009620, "end": 2055023}, {"filename": "/simdisk/.rockbox/langs/vietnamese.lng", "start": 2055023, "end": 2091718}, {"filename": "/simdisk/.rockbox/langs/vlaams.lng", "start": 2091718, "end": 2124126}, {"filename": "/simdisk/.rockbox/langs/voicestrings.zip", "start": 2124126, "end": 2920334}, {"filename": "/simdisk/.rockbox/langs/walon.lng", "start": 2920334, "end": 2953216}, {"filename": "/simdisk/.rockbox/rockbox-info.txt", "start": 2953216, "end": 2954229}, {"filename": "/simdisk/.rockbox/tagnavi.config", "start": 2954229, "end": 2963357}, {"filename": "/simdisk/.rockbox/talkclips.ignore", "start": 2963357, "end": 2963357}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.cfg", "start": 2963357, "end": 2964203}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.options", "start": 2964203, "end": 2970105}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.preferences", "start": 2970105, "end": 2972743}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.cfg", "start": 2972743, "end": 2974111}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.options", "start": 2974111, "end": 2981148}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.preferences", "start": 2981148, "end": 2984721}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.cfg", "start": 2984721, "end": 2986093}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.options", "start": 2986093, "end": 2993132}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.preferences", "start": 2993132, "end": 2996706}, {"filename": "/simdisk/.rockbox/themes/rockbox_default_icons.cfg", "start": 2996706, "end": 2996848}, {"filename": "/simdisk/.rockbox/themes/rockbox_failsafe.cfg", "start": 2996848, "end": 2997224}, {"filename": "/simdisk/.rockbox/themes/scrim.cfg", "start": 2997224, "end": 2997868}, {"filename": "/simdisk/.rockbox/themes/scrim.options", "start": 2997868, "end": 2999714}, {"filename": "/simdisk/.rockbox/themes/scrim.preferences", "start": 2999714, "end": 3001385}, {"filename": "/simdisk/.rockbox/themes/scrim_p.cfg", "start": 3001385, "end": 3002033}, {"filename": "/simdisk/.rockbox/trim.config", "start": 3002033, "end": 3004100}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.sbs", "start": 3004100, "end": 3021631}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.wps", "start": 3021631, "end": 3037153}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery.bmp", "start": 3037153, "end": 3046007}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging.bmp", "start": 3046007, "end": 3054861}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging_dark.bmp", "start": 3054861, "end": 3063715}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_dark.bmp", "start": 3063715, "end": 3072569}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/repeat.bmp", "start": 3072569, "end": 3078703}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/scrubber.bmp", "start": 3078703, "end": 3078817}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/shuffle.bmp", "start": 3078817, "end": 3080391}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.sbs", "start": 3080391, "end": 3099571}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.wps", "start": 3099571, "end": 3117812}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery.bmp", "start": 3117812, "end": 3126666}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery_charging.bmp", "start": 3126666, "end": 3135520}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/repeat.bmp", "start": 3135520, "end": 3141654}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/scrubber.bmp", "start": 3141654, "end": 3141768}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/shuffle.bmp", "start": 3141768, "end": 3143342}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.sbs", "start": 3143342, "end": 3162552}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.wps", "start": 3162552, "end": 3180919}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery.bmp", "start": 3180919, "end": 3189773}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery_charging.bmp", "start": 3189773, "end": 3198627}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/repeat.bmp", "start": 3198627, "end": 3204761}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/scrubber.bmp", "start": 3204761, "end": 3204875}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/shuffle.bmp", "start": 3204875, "end": 3206449}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.fms", "start": 3206449, "end": 3206581}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.sbs", "start": 3206581, "end": 3206713}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wps", "start": 3206713, "end": 3206845}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wrs", "start": 3206845, "end": 3206977}, {"filename": "/simdisk/.rockbox/wps/scrim.sbs", "start": 3206977, "end": 3227734}, {"filename": "/simdisk/.rockbox/wps/scrim.wps", "start": 3227734, "end": 3231249}, {"filename": "/simdisk/.rockbox/wps/scrim/volband.bmp", "start": 3231249, "end": 3235623}, {"filename": "/simdisk/.rockbox/wps/scrim/volfill.bmp", "start": 3235623, "end": 3239997}, {"filename": "/simdisk/.rockbox/wps/scrim_p.wps", "start": 3239997, "end": 3242617}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volband.bmp", "start": 3242617, "end": 3246991}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volfill.bmp", "start": 3246991, "end": 3251365}], "remote_package_size": 3251365});

  })();
