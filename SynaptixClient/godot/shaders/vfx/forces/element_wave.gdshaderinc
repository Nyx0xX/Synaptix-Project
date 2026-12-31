// Ground follows the same 9x9 caller grid as the installed forces.
uniform sampler2D field : filter_linear_mipmap, repeat_enable;
uniform float quality;
uniform bool calm;
uniform bool crowd;
uniform float gain = 1.0;
// Height of the real ground above the plane, in a 9 x 9 grid around the point. x: metres per cell.
uniform float bumps_cast[81];
uniform float bumps_attack[81];
uniform vec2 bump_cell = vec2(.6,1.75); // cast, attack

instance uniform float phase;
instance uniform vec4 clock; // seconds, rank, variation, visibility
instance uniform vec4 plane = vec4(0.,1.,0.,0.);
float sat(float x){return clamp(x,0.,1.);}
float fade(float a,float b,float x){return 1.-smoothstep(a,b,x);}
float hash(float p){
	p=fract(p*.1031);
	p*=p+33.33;
	return fract(p*(p+p));
}
vec3 rand3(float x){return vec3(hash(x+9.),hash(x+35.),hash(x+75.));}
vec3 radial(float a){return vec3(cos(a),0.,sin(a));}
float bump(int i){return phase<.5?bumps_cast[i]:bumps_attack[i];}
float floor_y(vec3 p){
	float flat_y=-dot(plane.xz,p.xz)/max(plane.y,.2);
	if(phase>1.5)return flat_y;
	vec2 g=clamp(p.xz/(phase<.5?bump_cell.x:bump_cell.y)+4.,vec2(0.),vec2(7.999));
	ivec2 c=ivec2(g);
	vec2 f=g-vec2(c);
	int i=c.y*9+c.x;
	return flat_y+mix(mix(bump(i),bump(i+1),f.x),mix(bump(i+9),bump(i+10),f.x),f.y);
}

uniform sampler2D drift : filter_linear_mipmap, repeat_disable;
instance uniform vec3 approach;
varying flat int kind;
varying vec3 local;
varying flat vec3 seed;
varying float opacity;
varying float spin;
varying vec3 world;

vec2 turn(vec2 p, float a){
	float c=cos(a),s=sin(a);
	return vec2(c*p.x-s*p.y,s*p.x+c*p.y);
}
float bell(float d,float w){return fade(0.,w,abs(d));}
float wave(float t,float a,float b){return smoothstep(a-.095,a,t)*fade(b-.36,b,t);}

void vertex(){
	kind=int(UV2.x+.5);
	float id=UV2.y, t=clock.x, rank=clock.y;
	bool burst=phase==1., hit=phase==2., last=rank>1.5;
	float key=clock.z*173.+INSTANCE_CUSTOM.w*7.;
	seed=rand3(id+key+float(kind));
	float a=id*2.39996+key+seed.x*.31;
	vec3 dir=radial(a);
	vec3 side=vec3(-dir.z,0.,dir.x);
	vec3 origin=MODEL_MATRIX[3].xyz;
	vec3 right=INV_VIEW_MATRIX[0].xyz, up=INV_VIEW_MATRIX[1].xyz;
	vec3 eye=INV_VIEW_MATRIX[3].xyz-origin;
	vec3 front=length(approach.xz)>.001 ? -normalize(vec3(approach.x,0.,approach.z)) : vec3(0.,0.,-1.);
	vec3 across=vec3(-front.z,0.,front.x);
	float signum=mod(id,2.)*2.-1.;
	float age=t-.23;
	float run=smoothstep(-.04,.72,age);
	float rad=1.2+5.4*run;
	float wide=(.88+.06*rank)*smoothstep(-.15,.26,age);
	float height=2.+rank*1.15;
	float end=last?1.93:1.60;
	float mark=last?.3:.5;
	float v=UV.y, u=UV.x*2.-1.;
	vec2 q=UV*2.-1.;
	local=vec3(q,0.);
	opacity=burst?fade(end-.52,end,t):(hit?fade(.17,.87,t):smoothstep(0.,.2,t)*fade(.65,.92,t));
	vec3 p=vec3(0.);
	spin=0.;
	if(kind==0){
		p=vec3(q.x,0.,q.y)*(burst?7.04:1.95);
		if(!ICE && burst){
			local.y=max(0.,q.y);
			p=7.04*(local.y*front+q.x*across);
			opacity*=smoothstep(-.045,.07,age);
		}
		p.y=floor_y(p)+.055;
		opacity*=1.-plane.w;
	}else if(kind==31){
		// Crystal growth is staggered by contact group. Recede along the same roots.
		float group=mod(id,3.);
		// Levels 1-3: a dense, lower ring close to the caster, fully up before the contact at 0.50 s.
		bool ring=burst && rank<.5;
		float start=last ? (.30+.30*group-.10*step(1.5,group)) : (ring?.38:.5);
		float dt=t-start;
		float growth=burst?smoothstep(-.13,.055,dt-.04*seed.y)*fade(ring?.69:.57,ring?1.17:1.05,dt):hit?(.48+.52*smoothstep(0.,.10,t)):smoothstep(0.,.44,t);
		float base=burst?(last?1.72:2.26)+group*1.39+seed.z*.75:hit?.34:.96;
		if(ring)base=1.50+.62*group+seed.z*.62;
		float h=burst?(1.61+.62*rank)*(.52+seed.x*.93)*(1.+.12*group):(.61+.33*rank)*(.53+.53*seed.x);
		float lean=.45+.39*seed.y;
		if(ring)h=(1.86-.16*group)*(.56+.72*seed.x);
		if(ring && group>1.5 && mod(id,2.)<.5)growth=0.;
		if(burst && !ring && !last && group>rank+.5)growth=0.;
		float near=dot(dir,eye/max(.01,length(eye)));
		h*=1.-.71*smoothstep(.69,.93,near);
		h*=growth;
		lean=min(lean,(6.78-base)/max(.01,h));
		float width=min(.61,h*(.14+.107*seed.z));
		if(ring)width*=1.27;
		p=dir*base;
		p.y=floor_y(p);
		p+=dir*(h*VERTEX.y*lean+width*VERTEX.x)+side*(width*VERTEX.z+h*VERTEX.y*(seed.z-.5)*.34);
		p.y+=h*VERTEX.y;
		local=VERTEX;
		opacity*=smoothstep(.01,.22,growth);
	}else if(kind==33){
		// One curved surface per wing. A rolling crest sweeps down its length.
		float angle=signum*v*wide*1.57;
		float crest=.82+.23*sin(PI*v)+.09*sin(25.*v-6.*age+id);
		float lift=height*crest*smoothstep(-.06,.31,age)*fade(.78,end-.15,age);
		vec3 ray=front*cos(angle)+across*sin(angle);
		p=ray*(rad-.58+.55*sin(UV.x*PI)+.28*sin(v*15.+age*5.));
		// Inside the front, keep distant rolls and open the near side for the player.
		float clearance=smoothstep(1.65,5.65,distance(p.xz,eye.xz));
		p.y=floor_y(p)-.08+UV.x*lift*clearance;
		opacity*=clearance;
		opacity*=smoothstep(-.03,.08,age);
		local=vec3(v,UV.x,id);
	}else if(kind==32 || kind==35){
		float size=.65+.4*seed.z;
		float ratio=1.;
		if(kind==35){
			float fly=smoothstep(0.,.23,t-.018*id);
			p=approach*(1.-fly)+across*signum*.23*fly;
			p.y+=.52+sin(PI*fly)*.36;
			size*=.15+.39*fly;
			opacity*=smoothstep(0.,.075,t)*fade(.23,.43,t);
		}else if(burst && !ICE){
			float x=(floor(id*.5)+.5)/(4.+2.*quality);
			float angle=signum*x*wide*1.45;
			vec3 ray=front*cos(angle)+across*sin(angle);
			float crest=.69+.32*sin(PI*x)+.23*seed.z;
			float rise=smoothstep(-.07,.32,age);
			float lift=height*crest*rise;
			p=ray*(rad-.45+.56*sin(6.*age+seed.y*5.));
			p.y=floor_y(p)+lift*(.31+.34*seed.y)+.4*sin(age*5.+seed.z);
			size*=min(2.5,.84+.51*lift)*(.80+.20*run);
			spin=signum*(age*2.23+.7*seed.z);
			local.z=p.y-floor_y(p);
			float depth=distance(eye,p);
			float far_view=smoothstep(4.5,9.,depth);
			size=min(size,depth*mix(.23,.52,far_view));
			opacity*=smoothstep(-.055,.08,age)*smoothstep(.65,2.5,depth);
		}else if(burst){
			float grow=smoothstep(.03,.74,t);
			p=dir*(1.+grow*(2.+3.*seed.z));
			p.y=floor_y(p)+.32+.49*seed.y+.43*t;
			size*=1.5+.9*grow;
			ratio=.41;
			opacity*=.59*smoothstep(.04,.43,t)*(rank<.5?.45:1.); // thin at levels 1-3: the ring is close to the caster
			spin=.45*t+seed.x;
		}else{
			p=radial(a+t*signum*2.)*(hit?.23+t*.64:.59);
			p.y=.4+seed.y*.68+t*.67;
			size*=hit?.85+.8*t:.62;
			if(!ICE && hit){
				size*=1.24+.13*rank;
				p.y=.69+.29*seed.y+.74*t;
			}
			opacity*=ICE?.52:.84;
			spin=t*signum*2.;
		}
		if(burst && !ICE && kind==32)local.z+=q.y*size*opacity*1.06;
		p+=size*opacity*(right*q.x+up*q.y*ratio)*(ICE?1.36:1.06);
	}else if(kind==34){
		if(burst && !ICE){
			float angle=signum*v*1.56*wide;
			float roll=age*(6.+seed.x*3.)-v*(3.2+seed.y*6.)+floor(id*.5)*2.71;
			float lift=(.33+.26*cos(roll)+.13*sin(v*17.+id))*height*smoothstep(.0,.42,age);
			p=(front*cos(angle)+across*sin(angle))*(rad-.8+.69*sin(roll));
			p.y=floor_y(p)+lift+u*(.27+seed.y*.42)*smoothstep(3.,7.,distance(p.xz,eye.xz));
			opacity*=smoothstep(.04,.25,age)*smoothstep(1.2,3.5,distance(eye,p));
		}else{
			float r=burst?min(6.8,.3+6.2*(t+.05*id)):(hit?.68:.94);
			float phi=signum*(a+v*4.+t*3.);
			p=radial(phi)*r;
			p.y=floor_y(p)+(burst?.33+.26*sin(5.*phi+4.*t):(hit && !ICE?.11+.77*v*v+.41*t:.16+v*1.5))+u*.074;
			if(burst)opacity*=smoothstep(0.,.27,t)*fade(.8,1.34,t);
		}
	}else{
		float flight=burst?t-(ICE?mark-.14: .19)-seed.z*.51:t-seed.z*.28;
		float life=clamp(flight,0.,1.);
		if(burst && !ICE){
			float angle=signum*(.10+1.37*hash(id*1.47+seed.z));
			dir=front*cos(angle)+across*sin(angle);
		}
		p=dir*(burst?min(6.94,1.+seed.x*2.+life*5.):1.-life*.57);
		p.y=floor_y(p)+.1+(burst?life*(1.-life)*(8.+seed.y*16.):life*2.5);
		float sz=(.025+seed.x*.085)*sin(life*PI);
		if(!ICE)sz*=(.72+.98*seed.z)*smoothstep(.4,1.9,distance(p,eye));
		p+=sz*(right*q.x+up*q.y*(ICE?1.5:1.));
		opacity*=smoothstep(.0,.04,life)*fade(.69,1.,life);
	}
	if(kind==31 && burst)opacity*=smoothstep(.4,1.5,distance(eye,p));
	if(!ICE && burst && kind==0){
		// Let the interior ground read through the dust in a close camera.
		float outside=smoothstep(5.,10.,length(eye));
		opacity*=.58+.42*outside;
	}
	opacity*=clock.w*gain;
	world=p;
	VERTEX=(VIEW_MATRIX*vec4(origin+p,1.)).xyz;
}

vec3 ochre(float l){
	vec3 lo=vec3(.056,.022,.011), mid=vec3(.40,.18,.056), hi=vec3(.99,.853,.64);
	return mix(mix(lo,mid,smoothstep(.08,.63,l)),hi,smoothstep(.56,1.06,l));
}
float ripple(float r,float t){
	return (bell(r-6.92*sat((t+.17)*2.51),.154)+.48*bell(r-6.52*sat((t+.17)*2.51),.062))*wave(t,-.08,.59);
}

void fragment(){
	float t=clock.x, rank=clock.y;
	bool burst=phase==1., hit=phase==2., last=rank>1.5;
	vec3 light=vec3(0.);
	float alpha=0.;
	float soft=calm?.29:1.;
	vec2 q=local.xy;
	if(kind==0){
		float r=length(q);
		vec4 n=texture(field,q*.71);
		float edge=bell(r-.985,.012);
		float inside=fade(.97,1.,r);
		float d=r*7.04;
		float a=atan(q.y,q.x+.000001);
		if(!burst){
			float lines=bell(r-.56,.034)+bell(r-.75,.01)+bell(r-.85,.014);
			float pattern=bell(r-.56-.16*cos(6.*a+t*2.),.016);
			float foam=inside*(n.g+.16)*bell(r-.64,.29);
			alpha=.56*foam;
			light=(ICE?vec3(.11,.59,1.):vec3(.88,.62,.32))*(foam+.69*lines+.89*pattern);
		}else if(ICE){
			float impact=last?.3:.5;
			float frozen=smoothstep(-.12,.08,t-r*impact);
			float swell=ripple(d,t-impact);
			if(last)swell+=ripple(d,t-.6)+ripple(d,t-.8);
			vec4 chips=texture(field,q*1.62+.036*n.ab);
			float snow=(.12+.44*chips.r+.56*n.b)*frozen;
			float cracks=(n.g+.39*chips.g)*snow;
			float star=bell(sin(a*6.+clock.z),.06)*bell(r-.58,.36);
			float water=bell(d-3.-1.7*sin(t*5.+n.a*.49),.38);
			alpha=inside*(.74+.24*n.a)*frozen;
			light=vec3(.017,.094,.253)*alpha+vec3(.07,.41,.72)*snow*inside*(.19+.46*water);
			light+=vec3(.41,.87,1.)*(cracks*.96+star*.28)*inside;
			light+=vec3(.19,.83,1.)*(edge*.95+soft*swell*(.68+.77*chips.b))*smoothstep(.0,.21,t);
		}else{
			float track=d-1.2-5.4*smoothstep(-.04,.72,t-.23);
			float shade=bell(track+.48,1.96);
			float dust=inside*(.39+.61*n.r+.4*n.b);
			float line=bell(track+.52*n.r,.087)+.51*bell(track+.38,.055);
			alpha=sat(.63*dust+.67*shade+.73*edge+.2*line);
			light=ochre(.54+.38*n.r-.59*shade)*alpha+vec3(.91,.71,.4)*(.72*edge+.26*line+.27*n.b*dust+.16*n.g*dust);
			// The half circle fades out behind the target instead of ending in a straight line.
			float back=smoothstep(0.,.16,q.y)*smoothstep(.08,.62,q.y+.75*(n.r-.5)+.12*(1.-abs(q.x)));
			alpha*=back;
			light*=back;
		}
	}else if(kind==31){
		vec3 nface=cross(dFdx(VERTEX),dFdy(VERTEX));
		vec3 normal=nface/max(length(nface),1.e-12);
		float face=abs(dot(normal,VIEW));
		float grazing=1.-clamp(face,0.,1.);
		float h=clamp(local.y,0.,1.);
		vec2 st=world.xz*.36+vec2(world.y*.07,world.y*.27)+normal.xy*.18;
		vec4 glass=texture(field,st);
		vec4 crack=texture(field,st*1.73+glass.ab*.032);
		float b=min(min(UV.x,UV.y),1.-UV.x-UV.y);
		float line=fade(.001,.002+1.15*fwidth(b),b);
		float prism=sat(.06+.63*normal.y-.52*normal.x+.13*glass.r+.22*h);
		float reverse=bell(h-.72+.22*glass.a+.32*normal.x,.16);
		vec3 depth=mix(vec3(.003,.029,.141),vec3(.012,.32,.67),prism);
		vec3 frost=mix(vec3(.21,.77,1.),vec3(.86,.96,1.),h);
		float snow=smoothstep(.78,1.19,h+.21*glass.b);
		float vein=glass.g*.39+crack.g*.21;
		light=mix(depth,frost,sat(.25*grazing+snow+.15*reverse+vein*.43));
		light+=soft*frost*(.63*line+.09*crack.b+.24*reverse+vein*.63);
		light+=vec3(.05,.72,1.)*bell(h+.15*normal.y+.075*glass.b-.19,.16);
		float gleam=bell(h-.68+.31*normal.x+glass.a*.18,.047);
		light+=vec3(.42,.83,1.)*gleam*.54*soft;
		alpha=.97;
		light*=alpha;
	}else if(kind==32 || kind==35){
		vec2 tile=floor(seed.xy*1.999);
		float swirl=spin;
		if(!ICE && burst && kind==32){
			swirl+=sign(spin)*bell(length(q),1.05)*(1.+.65*sin(t*4.+seed.z*7.));
		}
		vec2 rotated=turn(q,swirl);
		vec4 mist=texture(drift,(tile+.5+.49*clamp(rotated,vec2(-1.),vec2(1.)))*.5);
		float l=.49*mist.r+.22*mist.g+.15*(1.-mist.b)+.19*q.y;
		alpha=mist.a*fade(.83,1.,length(q));
		if(burst && !ICE && kind==32)alpha*=smoothstep(0.,.49,local.z);
		if(ICE)light=mix(vec3(.07,.25,.48),vec3(.71,.94,1.),sat(l+.22))*alpha;
		else {
			float grain=texture(field,q*1.6+seed.xy+.17*t).b;
			light=ochre(l+.094+.14*grain)*alpha;
		}
	}else if(kind==33){
		vec2 uv=vec2(q.x*1.16,q.y*.52-t*.43);
		vec4 n=texture(field,uv+local.z*.32);
		vec4 curl=texture(field,uv*1.74+n.ba*.15-t*.09);
		float flow=.48*n.r+.27*curl.r+.25*n.a;
		float contour=q.y+.34*(flow-.5);
		float ridge=bell(contour-.76,.19);
		alpha=fade(.66,1.,contour)*fade(.82,1.,q.x)*smoothstep(-.01,.09,q.y);
		light=ochre(.11+.46*flow+.34*q.y+.21*ridge+.19*curl.b)*alpha;
	}else if(kind==34){
		vec4 wind=texture(field,vec2(UV.y*.85-t*.33,UV.x*.056+seed.y));
		float w=bell(UV.x-.5+.56*(wind.r-.5),.41)*sin(PI*clamp(UV.y,0.,1.));
		alpha=w*sat(1.47*wind.b+wind.r-.25)*(burst && !ICE?.29:.81);
		light=ICE?vec3(.35,.84,1.)*alpha*1.55:vec3(.98,.83,.59)*alpha;
	}else{
		if(ICE){
			float diamond=fade(.31,.51,abs(q.x)+abs(q.y)*.65);
			float sparkle=bell(q.x,.095)+bell(q.y,.13);
			light=vec3(.66,.91,1.)*(diamond+sparkle*fade(.22,1.,length(q)))*1.85;
		}else{
			vec2 stone=turn(q,seed.x*6.28+t*6.);
			alpha=fade(.61,.78,max(abs(stone.x)*1.21,abs(stone.y))+.19*abs(q.x));
			if(seed.x>.66)alpha*=.86;
			light=ochre(seed.z*.53+.24*step(0.,q.y+.4*stone.x)+.084)*alpha;
		}
	}
	float amount=clamp(opacity,0.,1.);
	if(ICE && calm)light=mix(light,min(light,vec3(.36,.67,.87)),.85);
	ALBEDO=max(vec3(0.),light)*amount;
	ALPHA=clamp(alpha*amount,0.,1.);
}
