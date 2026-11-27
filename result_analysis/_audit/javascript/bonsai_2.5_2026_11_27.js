
function load() {
  fetch('/api/get').then(function(r){return r.json();}).then(function(d){
    document.getElementById('r1').textContent  = d.rpm1;
    document.getElementById('s1').textContent  = d.rpm1s;
    document.getElementById('rat1').textContent = d.ratio1;
    document.getElementById('r2').textContent  = d.rpm2;
    document.getElementById('s2').textContent  = d.rpm2s;
    document.getElementById('rat2').textContent = d.ratio2;
    document.getElementById('ratio1').value = d.ratio1;
    document.getElementById('ratio2').value = d.ratio2;
    document.getElementById('inPpr').value  = d.inPpr;
    document.getElementById('outPpr').value = d.outPpr;
    document.getElementById('staSsid').value = d.staSsid;
    document.getElementById('staPass').value = d.staPass;
    document.getElementById('apSsid').value  = d.apSsid;
    document.getElementById('apPass').value  = d.apPass;
    var l1 = document.getElementById('led1');
    var l2 = document.getElementById('led2');
    l1.className = 'led' + (d.sim1 ? ' on' : '');
    l2.className = 'led' + (d.sim2 ? ' on' : '');
  }).catch(function(e){});
}
function saveConfig() {
  var data = new URLSearchParams({
    ratio1: document.getElementById('ratio1').value,
    ratio2: document.getElementById('ratio2').value,
    inPpr:  document.getElementById('inPpr').value,
    outPpr: document.getElementById('outPpr').value,
    staSsid: document.getElementById('staSsid').value,
    staPass: document.getElementById('staPass').value,
    apSsid:  document.getElementById('apSsid').value,
    apPass:  document.getElementById('apPass').value
  });
  fetch('/api/set', { method: 'POST', body: data })
    .then(function(r){ return r.text(); })
    .then(function(t){ document.getElementById('status').textContent = t; });
}
load();
setInterval(load, 1000);
