/**
 * @author richt / http://richt.me
 * @author WestLangley / http://github.com/WestLangley
 *
 * W3C Device Orientation control (http://w3c.github.io/deviceorientation/spec-source-orientation.html)
 *
 * originally from https://github.com/mrdoob/three.js/blob/r93/examples/js/controls/DeviceOrientationControls.js
 */
import * as THREE from './three.module.js';

const DeviceOrientationControls = function ( object ) {

	var scope = this;

	this.object = object;
	this.object.rotation.reorder( 'YXZ' );

	this.enabled = true;

	this.deviceOrientation = null;
	var source = null, lastSample = 0, lastFrame = 0, initialized = false;
	var target = new THREE.Quaternion();
	this.screenOrientation = 0;

	this.alphaOffset = 0; // radians

	var onDeviceOrientationChangeEvent = function ( event ) {

		scope.acceptSample(event);

	};

	this.acceptSample = function(event) {
		if (![event.alpha,event.beta,event.gamma].every(v=>typeof v==='number'&&Number.isFinite(v))) return;
		const now=performance.now();
		if(source && source!==event.type && now-lastSample<1000) return;
		source=event.type;lastSample=now;scope.deviceOrientation=event;
	};

	var onScreenOrientationChangeEvent = function () {

		scope.screenOrientation = window.screen?.orientation?.angle ?? window.orientation ?? 0;

	};

	// The angles alpha, beta and gamma form a set of intrinsic Tait-Bryan angles of type Z-X'-Y''

	var setObjectQuaternion = function () {

		var zee = new THREE.Vector3( 0, 0, 1 );

		var euler = new THREE.Euler();

		var q0 = new THREE.Quaternion();

		var q1 = new THREE.Quaternion( - Math.sqrt( 0.5 ), 0, 0, Math.sqrt( 0.5 ) ); // - PI/2 around the x-axis

		return function ( quaternion, alpha, beta, gamma, orient ) {

			euler.set( beta, alpha, - gamma, 'YXZ' ); // 'ZXY' for the device, but 'YXZ' for us

			quaternion.setFromEuler( euler ); // orient the device

			quaternion.multiply( q1 ); // camera looks out the back of the device, not the top

			quaternion.multiply( q0.setFromAxisAngle( zee, - orient ) ); // adjust for screen orientation

		};

	}();

	this.connect = function () {

		onScreenOrientationChangeEvent(); // run once on load

		window.addEventListener( 'orientationchange', onScreenOrientationChangeEvent, false );
		window.addEventListener( 'deviceorientation', onDeviceOrientationChangeEvent, false );

		scope.deviceOrientation=null;source=null;lastSample=0;lastFrame=0;initialized=false;
		scope.enabled = true;

	};

	this.disconnect = function () {

		window.removeEventListener( 'orientationchange', onScreenOrientationChangeEvent, false );
		window.removeEventListener( 'deviceorientation', onDeviceOrientationChangeEvent, false );

		scope.enabled = false;

	};

	this.update = function () {

		if ( scope.enabled === false ) return;

		var device = scope.deviceOrientation;

		if ( device ) {

			var alpha = device.alpha ? THREE.MathUtils.degToRad( device.alpha ) + scope.alphaOffset : 0; // Z

			var beta = device.beta ? THREE.MathUtils.degToRad( device.beta ) : 0; // X'

			var gamma = device.gamma ? THREE.MathUtils.degToRad( device.gamma ) : 0; // Y''

			var orient = scope.screenOrientation ? THREE.MathUtils.degToRad( scope.screenOrientation ) : 0; // O

			setObjectQuaternion( target, alpha, beta, gamma, orient );
			const now=performance.now(),dt=lastFrame?Math.min(.1,(now-lastFrame)/1000):1/60;
			lastFrame=now;
			if(!initialized){scope.object.quaternion.copy(target);initialized=true;}
			else scope.object.quaternion.slerp(target,1-Math.exp(-dt/0.065));

		}


	};

	this.dispose = function () {

		scope.disconnect();

	};

	this.connect();

};

export default DeviceOrientationControls;
