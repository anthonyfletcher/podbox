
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
    loadPackage({"files": [{"filename": "/simdisk/.rockbox/bookmark.ignore", "start": 0, "end": 0}, {"filename": "/simdisk/.rockbox/codepages/932.cp", "start": 0, "end": 65536}, {"filename": "/simdisk/.rockbox/codepages/936.cp", "start": 65536, "end": 131072}, {"filename": "/simdisk/.rockbox/codepages/949.cp", "start": 131072, "end": 196608}, {"filename": "/simdisk/.rockbox/codepages/950.cp", "start": 196608, "end": 262144}, {"filename": "/simdisk/.rockbox/codepages/iso.cp", "start": 262144, "end": 264448}, {"filename": "/simdisk/.rockbox/database.ignore", "start": 264448, "end": 264448}, {"filename": "/simdisk/.rockbox/default-config.cfg", "start": 264448, "end": 265331}, {"filename": "/simdisk/.rockbox/docs/COPYING.txt", "start": 265331, "end": 280458}, {"filename": "/simdisk/.rockbox/docs/LICENSES.txt", "start": 280458, "end": 311828}, {"filename": "/simdisk/.rockbox/docs/sample.colours", "start": 311828, "end": 311910}, {"filename": "/simdisk/.rockbox/docs/sample.icons", "start": 311910, "end": 312139}, {"filename": "/simdisk/.rockbox/docs/settings-help.txt", "start": 312139, "end": 420406}, {"filename": "/simdisk/.rockbox/icons/line_in.png", "start": 420406, "end": 424022}, {"filename": "/simdisk/.rockbox/icons/tango_icons.16x16.bmp", "start": 424022, "end": 456912}, {"filename": "/simdisk/.rockbox/icons/tango_icons_viewers.16x16.bmp", "start": 456912, "end": 468298}, {"filename": "/simdisk/.rockbox/icons/viewers.6x8x16.bmp", "start": 468298, "end": 470432}, {"filename": "/simdisk/.rockbox/langs/InvalidVoice_english.talk", "start": 470432, "end": 474548}, {"filename": "/simdisk/.rockbox/langs/arabic.lng", "start": 474548, "end": 508654}, {"filename": "/simdisk/.rockbox/langs/basque.lng", "start": 508654, "end": 541080}, {"filename": "/simdisk/.rockbox/langs/bulgarian.lng", "start": 541080, "end": 588626}, {"filename": "/simdisk/.rockbox/langs/catala.lng", "start": 588626, "end": 621903}, {"filename": "/simdisk/.rockbox/langs/chinese-simp.lng", "start": 621903, "end": 654032}, {"filename": "/simdisk/.rockbox/langs/chinese-trad.lng", "start": 654032, "end": 686178}, {"filename": "/simdisk/.rockbox/langs/czech.lng", "start": 686178, "end": 720217}, {"filename": "/simdisk/.rockbox/langs/dansk.lng", "start": 720217, "end": 752319}, {"filename": "/simdisk/.rockbox/langs/deutsch.lng", "start": 752319, "end": 789020}, {"filename": "/simdisk/.rockbox/langs/eesti.lng", "start": 789020, "end": 820886}, {"filename": "/simdisk/.rockbox/langs/english-us.lng", "start": 820886, "end": 852031}, {"filename": "/simdisk/.rockbox/langs/english.lng", "start": 852031, "end": 883214}, {"filename": "/simdisk/.rockbox/langs/espanol.lng", "start": 883214, "end": 922490}, {"filename": "/simdisk/.rockbox/langs/esperanto.lng", "start": 922490, "end": 954397}, {"filename": "/simdisk/.rockbox/langs/finnish.lng", "start": 954397, "end": 987283}, {"filename": "/simdisk/.rockbox/langs/francais.lng", "start": 987283, "end": 1027103}, {"filename": "/simdisk/.rockbox/langs/galego.lng", "start": 1027103, "end": 1060442}, {"filename": "/simdisk/.rockbox/langs/greek.lng", "start": 1060442, "end": 1104599}, {"filename": "/simdisk/.rockbox/langs/hebrew.lng", "start": 1104599, "end": 1139873}, {"filename": "/simdisk/.rockbox/langs/hindi.lng", "start": 1139873, "end": 1174297}, {"filename": "/simdisk/.rockbox/langs/hrvatski.lng", "start": 1174297, "end": 1207711}, {"filename": "/simdisk/.rockbox/langs/islenska.lng", "start": 1207711, "end": 1239462}, {"filename": "/simdisk/.rockbox/langs/italiano.lng", "start": 1239462, "end": 1276054}, {"filename": "/simdisk/.rockbox/langs/japanese.lng", "start": 1276054, "end": 1321673}, {"filename": "/simdisk/.rockbox/langs/korean.lng", "start": 1321673, "end": 1356100}, {"filename": "/simdisk/.rockbox/langs/latviesu.lng", "start": 1356100, "end": 1391952}, {"filename": "/simdisk/.rockbox/langs/lietuviu.lng", "start": 1391952, "end": 1424959}, {"filename": "/simdisk/.rockbox/langs/magyar.lng", "start": 1424959, "end": 1461073}, {"filename": "/simdisk/.rockbox/langs/moldoveneste.lng", "start": 1461073, "end": 1495487}, {"filename": "/simdisk/.rockbox/langs/nederlands.lng", "start": 1495487, "end": 1531389}, {"filename": "/simdisk/.rockbox/langs/norsk-nynorsk.lng", "start": 1531389, "end": 1563264}, {"filename": "/simdisk/.rockbox/langs/norsk.lng", "start": 1563264, "end": 1595388}, {"filename": "/simdisk/.rockbox/langs/polski.lng", "start": 1595388, "end": 1633768}, {"filename": "/simdisk/.rockbox/langs/portugues-brasileiro.lng", "start": 1633768, "end": 1671397}, {"filename": "/simdisk/.rockbox/langs/portugues.lng", "start": 1671397, "end": 1704775}, {"filename": "/simdisk/.rockbox/langs/romaneste.lng", "start": 1704775, "end": 1739188}, {"filename": "/simdisk/.rockbox/langs/russian.lng", "start": 1739188, "end": 1785351}, {"filename": "/simdisk/.rockbox/langs/slovak.lng", "start": 1785351, "end": 1820119}, {"filename": "/simdisk/.rockbox/langs/slovenscina.lng", "start": 1820119, "end": 1851985}, {"filename": "/simdisk/.rockbox/langs/srpski.lng", "start": 1851985, "end": 1896646}, {"filename": "/simdisk/.rockbox/langs/svenska.lng", "start": 1896646, "end": 1930615}, {"filename": "/simdisk/.rockbox/langs/tagalog.lng", "start": 1930615, "end": 1962645}, {"filename": "/simdisk/.rockbox/langs/thai.lng", "start": 1962645, "end": 2006060}, {"filename": "/simdisk/.rockbox/langs/turkce.lng", "start": 2006060, "end": 2040657}, {"filename": "/simdisk/.rockbox/langs/ukrainian.lng", "start": 2040657, "end": 2086566}, {"filename": "/simdisk/.rockbox/langs/vietnamese.lng", "start": 2086566, "end": 2123813}, {"filename": "/simdisk/.rockbox/langs/vlaams.lng", "start": 2123813, "end": 2156780}, {"filename": "/simdisk/.rockbox/langs/voicestrings.zip", "start": 2156780, "end": 2964656}, {"filename": "/simdisk/.rockbox/langs/walon.lng", "start": 2964656, "end": 2998097}, {"filename": "/simdisk/.rockbox/rockbox-info.txt", "start": 2998097, "end": 2999110}, {"filename": "/simdisk/.rockbox/tagnavi.config", "start": 2999110, "end": 3008019}, {"filename": "/simdisk/.rockbox/talkclips.ignore", "start": 3008019, "end": 3008019}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.cfg", "start": 3008019, "end": 3009006}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.options", "start": 3009006, "end": 3015242}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.preferences", "start": 3015242, "end": 3018066}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.cfg", "start": 3018066, "end": 3019580}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.options", "start": 3019580, "end": 3026951}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.preferences", "start": 3026951, "end": 3030710}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.cfg", "start": 3030710, "end": 3032229}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.options", "start": 3032229, "end": 3039602}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.preferences", "start": 3039602, "end": 3043362}, {"filename": "/simdisk/.rockbox/themes/rockbox_default_icons.cfg", "start": 3043362, "end": 3043504}, {"filename": "/simdisk/.rockbox/themes/rockbox_failsafe.cfg", "start": 3043504, "end": 3043880}, {"filename": "/simdisk/.rockbox/themes/scrim.cfg", "start": 3043880, "end": 3044556}, {"filename": "/simdisk/.rockbox/themes/scrim.options", "start": 3044556, "end": 3046402}, {"filename": "/simdisk/.rockbox/themes/scrim.preferences", "start": 3046402, "end": 3048073}, {"filename": "/simdisk/.rockbox/themes/scrim_p.cfg", "start": 3048073, "end": 3048755}, {"filename": "/simdisk/.rockbox/trim.config", "start": 3048755, "end": 3050822}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.fms", "start": 3050822, "end": 3057675}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.sbs", "start": 3057675, "end": 3097047}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.wps", "start": 3097047, "end": 3112889}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery.bmp", "start": 3112889, "end": 3121743}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging.bmp", "start": 3121743, "end": 3130597}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging_dark.bmp", "start": 3130597, "end": 3139451}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_dark.bmp", "start": 3139451, "end": 3148305}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/dial_light.bmp", "start": 3148305, "end": 3148399}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/dial_needle.bmp", "start": 3148399, "end": 3148553}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/nocover.bmp", "start": 3148553, "end": 3228863}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/nocover_turned.bmp", "start": 3228863, "end": 3329381}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/repeat.bmp", "start": 3329381, "end": 3335515}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/scrubber.bmp", "start": 3335515, "end": 3335629}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/shuffle.bmp", "start": 3335629, "end": 3337203}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.fms", "start": 3337203, "end": 3345547}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.sbs", "start": 3345547, "end": 3388544}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.wps", "start": 3388544, "end": 3407107}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery.bmp", "start": 3407107, "end": 3415961}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery_charging.bmp", "start": 3415961, "end": 3424815}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/dial_light.bmp", "start": 3424815, "end": 3424909}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/dial_needle.bmp", "start": 3424909, "end": 3425063}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/nocover.bmp", "start": 3425063, "end": 3505373}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/nocover_turned.bmp", "start": 3505373, "end": 3605891}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/repeat.bmp", "start": 3605891, "end": 3612025}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/scrubber.bmp", "start": 3612025, "end": 3612139}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/shuffle.bmp", "start": 3612139, "end": 3613713}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.fms", "start": 3613713, "end": 3622082}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.sbs", "start": 3622082, "end": 3665171}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.wps", "start": 3665171, "end": 3683861}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery.bmp", "start": 3683861, "end": 3692715}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery_charging.bmp", "start": 3692715, "end": 3701569}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/dial_light.bmp", "start": 3701569, "end": 3701663}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/dial_needle.bmp", "start": 3701663, "end": 3701817}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/nocover.bmp", "start": 3701817, "end": 3782127}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/nocover_turned.bmp", "start": 3782127, "end": 3882645}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/repeat.bmp", "start": 3882645, "end": 3888779}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/scrubber.bmp", "start": 3888779, "end": 3888893}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/shuffle.bmp", "start": 3888893, "end": 3890467}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.fms", "start": 3890467, "end": 3890599}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.sbs", "start": 3890599, "end": 3890731}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wps", "start": 3890731, "end": 3890863}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wrs", "start": 3890863, "end": 3890995}, {"filename": "/simdisk/.rockbox/wps/scrim.fms", "start": 3890995, "end": 3904759}, {"filename": "/simdisk/.rockbox/wps/scrim.sbs", "start": 3904759, "end": 3927574}, {"filename": "/simdisk/.rockbox/wps/scrim.wps", "start": 3927574, "end": 3931129}, {"filename": "/simdisk/.rockbox/wps/scrim/dial_needle.bmp", "start": 3931129, "end": 3931455}, {"filename": "/simdisk/.rockbox/wps/scrim/volband.bmp", "start": 3931455, "end": 3935829}, {"filename": "/simdisk/.rockbox/wps/scrim/volfill.bmp", "start": 3935829, "end": 3940203}, {"filename": "/simdisk/.rockbox/wps/scrim_p.fms", "start": 3940203, "end": 3953969}, {"filename": "/simdisk/.rockbox/wps/scrim_p.wps", "start": 3953969, "end": 3956589}, {"filename": "/simdisk/.rockbox/wps/scrim_p/dial_needle.bmp", "start": 3956589, "end": 3956915}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volband.bmp", "start": 3956915, "end": 3961289}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volfill.bmp", "start": 3961289, "end": 3965663}], "remote_package_size": 3965663});

  })();
