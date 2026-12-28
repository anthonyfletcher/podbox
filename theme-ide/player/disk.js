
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
    loadPackage({"files": [{"filename": "/simdisk/.rockbox/bookmark.ignore", "start": 0, "end": 0}, {"filename": "/simdisk/.rockbox/codepages/932.cp", "start": 0, "end": 65536}, {"filename": "/simdisk/.rockbox/codepages/936.cp", "start": 65536, "end": 131072}, {"filename": "/simdisk/.rockbox/codepages/949.cp", "start": 131072, "end": 196608}, {"filename": "/simdisk/.rockbox/codepages/950.cp", "start": 196608, "end": 262144}, {"filename": "/simdisk/.rockbox/codepages/iso.cp", "start": 262144, "end": 264448}, {"filename": "/simdisk/.rockbox/database.ignore", "start": 264448, "end": 264448}, {"filename": "/simdisk/.rockbox/default-config.cfg", "start": 264448, "end": 265331}, {"filename": "/simdisk/.rockbox/docs/COPYING.txt", "start": 265331, "end": 280458}, {"filename": "/simdisk/.rockbox/docs/LICENSES.txt", "start": 280458, "end": 314356}, {"filename": "/simdisk/.rockbox/docs/sample.colours", "start": 314356, "end": 314438}, {"filename": "/simdisk/.rockbox/docs/sample.icons", "start": 314438, "end": 314667}, {"filename": "/simdisk/.rockbox/docs/settings-help.txt", "start": 314667, "end": 424336}, {"filename": "/simdisk/.rockbox/icons/line_in.png", "start": 424336, "end": 427952}, {"filename": "/simdisk/.rockbox/icons/tango_icons.16x16.bmp", "start": 427952, "end": 460842}, {"filename": "/simdisk/.rockbox/icons/tango_icons_viewers.16x16.bmp", "start": 460842, "end": 472228}, {"filename": "/simdisk/.rockbox/icons/viewers.6x8x16.bmp", "start": 472228, "end": 474362}, {"filename": "/simdisk/.rockbox/langs/InvalidVoice_english.talk", "start": 474362, "end": 478478}, {"filename": "/simdisk/.rockbox/langs/arabic.lng", "start": 478478, "end": 512798}, {"filename": "/simdisk/.rockbox/langs/basque.lng", "start": 512798, "end": 545438}, {"filename": "/simdisk/.rockbox/langs/bulgarian.lng", "start": 545438, "end": 593198}, {"filename": "/simdisk/.rockbox/langs/catala.lng", "start": 593198, "end": 626689}, {"filename": "/simdisk/.rockbox/langs/chinese-simp.lng", "start": 626689, "end": 659030}, {"filename": "/simdisk/.rockbox/langs/chinese-trad.lng", "start": 659030, "end": 691390}, {"filename": "/simdisk/.rockbox/langs/czech.lng", "start": 691390, "end": 725643}, {"filename": "/simdisk/.rockbox/langs/dansk.lng", "start": 725643, "end": 757959}, {"filename": "/simdisk/.rockbox/langs/deutsch.lng", "start": 757959, "end": 794906}, {"filename": "/simdisk/.rockbox/langs/eesti.lng", "start": 794906, "end": 826986}, {"filename": "/simdisk/.rockbox/langs/english-us.lng", "start": 826986, "end": 858345}, {"filename": "/simdisk/.rockbox/langs/english.lng", "start": 858345, "end": 889742}, {"filename": "/simdisk/.rockbox/langs/espanol.lng", "start": 889742, "end": 929269}, {"filename": "/simdisk/.rockbox/langs/esperanto.lng", "start": 929269, "end": 961390}, {"filename": "/simdisk/.rockbox/langs/finnish.lng", "start": 961390, "end": 994490}, {"filename": "/simdisk/.rockbox/langs/francais.lng", "start": 994490, "end": 1034584}, {"filename": "/simdisk/.rockbox/langs/galego.lng", "start": 1034584, "end": 1068137}, {"filename": "/simdisk/.rockbox/langs/greek.lng", "start": 1068137, "end": 1112508}, {"filename": "/simdisk/.rockbox/langs/hebrew.lng", "start": 1112508, "end": 1147996}, {"filename": "/simdisk/.rockbox/langs/hindi.lng", "start": 1147996, "end": 1182634}, {"filename": "/simdisk/.rockbox/langs/hrvatski.lng", "start": 1182634, "end": 1216262}, {"filename": "/simdisk/.rockbox/langs/islenska.lng", "start": 1216262, "end": 1248227}, {"filename": "/simdisk/.rockbox/langs/italiano.lng", "start": 1248227, "end": 1285064}, {"filename": "/simdisk/.rockbox/langs/japanese.lng", "start": 1285064, "end": 1331000}, {"filename": "/simdisk/.rockbox/langs/korean.lng", "start": 1331000, "end": 1365641}, {"filename": "/simdisk/.rockbox/langs/latviesu.lng", "start": 1365641, "end": 1401707}, {"filename": "/simdisk/.rockbox/langs/lietuviu.lng", "start": 1401707, "end": 1434928}, {"filename": "/simdisk/.rockbox/langs/magyar.lng", "start": 1434928, "end": 1471256}, {"filename": "/simdisk/.rockbox/langs/moldoveneste.lng", "start": 1471256, "end": 1505884}, {"filename": "/simdisk/.rockbox/langs/nederlands.lng", "start": 1505884, "end": 1542019}, {"filename": "/simdisk/.rockbox/langs/norsk-nynorsk.lng", "start": 1542019, "end": 1574108}, {"filename": "/simdisk/.rockbox/langs/norsk.lng", "start": 1574108, "end": 1606446}, {"filename": "/simdisk/.rockbox/langs/polski.lng", "start": 1606446, "end": 1645056}, {"filename": "/simdisk/.rockbox/langs/portugues-brasileiro.lng", "start": 1645056, "end": 1682944}, {"filename": "/simdisk/.rockbox/langs/portugues.lng", "start": 1682944, "end": 1716536}, {"filename": "/simdisk/.rockbox/langs/romaneste.lng", "start": 1716536, "end": 1751163}, {"filename": "/simdisk/.rockbox/langs/russian.lng", "start": 1751163, "end": 1797540}, {"filename": "/simdisk/.rockbox/langs/slovak.lng", "start": 1797540, "end": 1832522}, {"filename": "/simdisk/.rockbox/langs/slovenscina.lng", "start": 1832522, "end": 1864602}, {"filename": "/simdisk/.rockbox/langs/srpski.lng", "start": 1864602, "end": 1909477}, {"filename": "/simdisk/.rockbox/langs/svenska.lng", "start": 1909477, "end": 1943676}, {"filename": "/simdisk/.rockbox/langs/tagalog.lng", "start": 1943676, "end": 1975920}, {"filename": "/simdisk/.rockbox/langs/thai.lng", "start": 1975920, "end": 2019549}, {"filename": "/simdisk/.rockbox/langs/turkce.lng", "start": 2019549, "end": 2054360}, {"filename": "/simdisk/.rockbox/langs/ukrainian.lng", "start": 2054360, "end": 2100483}, {"filename": "/simdisk/.rockbox/langs/vietnamese.lng", "start": 2100483, "end": 2137944}, {"filename": "/simdisk/.rockbox/langs/vlaams.lng", "start": 2137944, "end": 2171125}, {"filename": "/simdisk/.rockbox/langs/voicestrings.zip", "start": 2171125, "end": 2984208}, {"filename": "/simdisk/.rockbox/langs/walon.lng", "start": 2984208, "end": 3017863}, {"filename": "/simdisk/.rockbox/rockbox-info.txt", "start": 3017863, "end": 3018876}, {"filename": "/simdisk/.rockbox/tagnavi.config", "start": 3018876, "end": 3027785}, {"filename": "/simdisk/.rockbox/talkclips.ignore", "start": 3027785, "end": 3027785}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.cfg", "start": 3027785, "end": 3028772}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.options", "start": 3028772, "end": 3035008}, {"filename": "/simdisk/.rockbox/themes/iclassic_square.preferences", "start": 3035008, "end": 3037832}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.cfg", "start": 3037832, "end": 3039346}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.options", "start": 3039346, "end": 3046717}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_dark.preferences", "start": 3046717, "end": 3050476}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.cfg", "start": 3050476, "end": 3051995}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.options", "start": 3051995, "end": 3059368}, {"filename": "/simdisk/.rockbox/themes/iclassic_square_light.preferences", "start": 3059368, "end": 3063128}, {"filename": "/simdisk/.rockbox/themes/rockbox_default_icons.cfg", "start": 3063128, "end": 3063270}, {"filename": "/simdisk/.rockbox/themes/rockbox_failsafe.cfg", "start": 3063270, "end": 3063646}, {"filename": "/simdisk/.rockbox/themes/scrim.cfg", "start": 3063646, "end": 3064322}, {"filename": "/simdisk/.rockbox/themes/scrim.options", "start": 3064322, "end": 3066168}, {"filename": "/simdisk/.rockbox/themes/scrim.preferences", "start": 3066168, "end": 3067839}, {"filename": "/simdisk/.rockbox/themes/scrim_p.cfg", "start": 3067839, "end": 3068521}, {"filename": "/simdisk/.rockbox/trim.config", "start": 3068521, "end": 3070588}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.fms", "start": 3070588, "end": 3077441}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.sbs", "start": 3077441, "end": 3116813}, {"filename": "/simdisk/.rockbox/wps/iclassic_square.wps", "start": 3116813, "end": 3132655}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery.bmp", "start": 3132655, "end": 3141509}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging.bmp", "start": 3141509, "end": 3150363}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_charging_dark.bmp", "start": 3150363, "end": 3159217}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/battery_dark.bmp", "start": 3159217, "end": 3168071}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/dial_light.bmp", "start": 3168071, "end": 3168165}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/dial_needle.bmp", "start": 3168165, "end": 3168319}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/nocover.bmp", "start": 3168319, "end": 3248629}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/nocover_turned.bmp", "start": 3248629, "end": 3349147}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/repeat.bmp", "start": 3349147, "end": 3355281}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/scrubber.bmp", "start": 3355281, "end": 3355395}, {"filename": "/simdisk/.rockbox/wps/iclassic_square/shuffle.bmp", "start": 3355395, "end": 3356969}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.fms", "start": 3356969, "end": 3365313}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.sbs", "start": 3365313, "end": 3408310}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark.wps", "start": 3408310, "end": 3426873}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery.bmp", "start": 3426873, "end": 3435727}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/battery_charging.bmp", "start": 3435727, "end": 3444581}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/dial_light.bmp", "start": 3444581, "end": 3444675}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/dial_needle.bmp", "start": 3444675, "end": 3444829}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/nocover.bmp", "start": 3444829, "end": 3525139}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/nocover_turned.bmp", "start": 3525139, "end": 3625657}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/repeat.bmp", "start": 3625657, "end": 3631791}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/scrubber.bmp", "start": 3631791, "end": 3631905}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_dark/shuffle.bmp", "start": 3631905, "end": 3633479}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.fms", "start": 3633479, "end": 3641848}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.sbs", "start": 3641848, "end": 3684937}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light.wps", "start": 3684937, "end": 3703627}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery.bmp", "start": 3703627, "end": 3712481}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/battery_charging.bmp", "start": 3712481, "end": 3721335}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/dial_light.bmp", "start": 3721335, "end": 3721429}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/dial_needle.bmp", "start": 3721429, "end": 3721583}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/nocover.bmp", "start": 3721583, "end": 3801893}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/nocover_turned.bmp", "start": 3801893, "end": 3902411}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/repeat.bmp", "start": 3902411, "end": 3908545}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/scrubber.bmp", "start": 3908545, "end": 3908659}, {"filename": "/simdisk/.rockbox/wps/iclassic_square_light/shuffle.bmp", "start": 3908659, "end": 3910233}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.fms", "start": 3910233, "end": 3910365}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.sbs", "start": 3910365, "end": 3910497}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wps", "start": 3910497, "end": 3910629}, {"filename": "/simdisk/.rockbox/wps/rockbox_failsafe.wrs", "start": 3910629, "end": 3910761}, {"filename": "/simdisk/.rockbox/wps/scrim.fms", "start": 3910761, "end": 3924525}, {"filename": "/simdisk/.rockbox/wps/scrim.sbs", "start": 3924525, "end": 3947978}, {"filename": "/simdisk/.rockbox/wps/scrim.wps", "start": 3947978, "end": 3951723}, {"filename": "/simdisk/.rockbox/wps/scrim/dial_needle.bmp", "start": 3951723, "end": 3952049}, {"filename": "/simdisk/.rockbox/wps/scrim/volband.bmp", "start": 3952049, "end": 3956423}, {"filename": "/simdisk/.rockbox/wps/scrim/volfill.bmp", "start": 3956423, "end": 3960797}, {"filename": "/simdisk/.rockbox/wps/scrim_p.fms", "start": 3960797, "end": 3974563}, {"filename": "/simdisk/.rockbox/wps/scrim_p.wps", "start": 3974563, "end": 3977357}, {"filename": "/simdisk/.rockbox/wps/scrim_p/dial_needle.bmp", "start": 3977357, "end": 3977683}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volband.bmp", "start": 3977683, "end": 3982057}, {"filename": "/simdisk/.rockbox/wps/scrim_p/volfill.bmp", "start": 3982057, "end": 3986431}], "remote_package_size": 3986431});

  })();
