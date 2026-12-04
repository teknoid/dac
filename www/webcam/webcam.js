function high() {
	window.location.href = "/webcam/h/webcam.html";
}

function low() {
	window.location.href = "/webcam/l/webcam.html";
}

function live(res) {
	var hours = document.querySelectorAll('#navigation-top > ul > li');
	for (var i = 0; i < hours.length; i++) {
		hours[i].style.background = '#fff';
	}
	document.getElementById('video').style.display = "none";
	document.getElementById('navigation-top').style.display = "block";
	document.getElementById("image").style.display = "inline";
	if (res) {
		window.location.href = res;
	} else {
		window.location.href = window.location.href;
	}
}

function picture(e, src) {
	document.querySelector('.sensors').style.display = "none";
	document.getElementById('video').style.display = "none";
	var hours = document.querySelectorAll('#navigation-top > ul > li');
	for (var i = 0; i < hours.length; i++) {
		hours[i].style.background = '#fff';
	}
	e.style.background = '#efefef';
	var myImage = document.getElementById("image");
	myImage.style.display = "inline";
	myImage.src = src;

}

function video(vidURL) {
	document.querySelector('.sensors').style.display = "none";
	document.getElementById('image').style.display = "none";
	document.getElementById('navigation-top').style.display = "none";
	var myVideo = document.getElementById('video');
	myVideo.style.display = "inline";
	myVideo.src = vidURL;
	myVideo.load();
	myVideo.play();
}

function loadVideos() {
	var request = new XMLHttpRequest();
	request.open("GET", "../videos.php");
	request.addEventListener('load', function(event) {
		if (this.status == 200) {
			var items = JSON.parse(this.responseText);
			for (var i = 0; i < items.length; i++) {
				var item = items[i];
				var li = document.createElement("li");
				li.appendChild(document.createTextNode(item.name));
				li.setAttribute('onclick', 'video("../videos/' + item.file + '")')
				document.getElementById("videos").appendChild(li);
			}
		}
	});
	request.send();
}


function updateImage() {
	var curr = document.getElementById("image");
	if (curr.src.indexOf("&ts=") > -1) {
		curr.src = curr.src.substring(0, curr.src.lastIndexOf("&ts=")) + "&ts=" + new Date().getTime();
	}
}

function updateTime() {
	var request = new XMLHttpRequest();
	request.open("GET", "../mtime");
	request.addEventListener('load', function(event) {
		if (this.status == 200) {
			var item = document.querySelector('.sensors .mtime');
			if (item) { 
				var value = item.querySelector('.v');
				value.innerHTML = this.responseText;
			}
		}
	});
	request.send();
}

function updateSensors() {
	var request = new XMLHttpRequest();
	request.open("GET", "../sensors.json");
	request.addEventListener('load', function(event) {
		if (this.status == 200) {
			var data = JSON.parse(this.responseText);
			Object.entries(data).forEach(([k, v]) => {
				var item = document.querySelector('.sensors .' + k);
				if (item) { 
					var value = item.querySelector('.v');
					value.innerHTML = Number(v).toLocaleString('de-DE');
				}
			});
		}
	});
	request.send();
}

function update() {
	updateImage();
	updateTime();
}

window.onload = function() {
	update();
	updateSensors();
	loadVideos();

	setInterval(update, 10000);
	setInterval(updateSensors, 30000);
}
