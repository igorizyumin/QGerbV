/*------------------------------------------------------------------------------
	Filename: example3.cpp
	
	Description: Loads example3-input.gbx, duplicates it and offsets it to the
		right by the width of the layer, changed the rendered color of the
		second image, then exports a PNG rendering of the overlaid images.

	Instructions: Make sure you are in the example-code directory, and compile
		this program with the following command:

	c++ -Wall -g `pkg-config --cflags libgerbv` `pkg-config --libs libgerbv` example3.cpp -o example3

	Run with the following command:
	
	./example3

	Common compiling problems:
		1. If you are compiling gerbv from source, make sure you run
			"make install" before trying to compile this example. This
			ensures libgerbv is correctly installed and can be found.
		2. If you installed gerbv to "/usr/local" (the default), many
			distributions don't correctly point pkgconfig to this target.
			To fix this, add the following to your ~/.bashrc file:
			
			export PKG_CONFIG_PATH=/usr/local/lib/pkgconfig/:/usr/lib/pkgconfig/ 

	Note: libgerbv is a C++-only library (C++23); its public header uses
		std::string, std::unique_ptr and other C++ constructs, so this
		example has to be compiled with a C++ compiler.
------------------------------------------------------------------------------*/

#include "gerbv.h"

#include <print>

int
main() {
	/* create a top level libgerbv structure */
	gerbv_project_t *mainProject = gerbv_create_project();

	/* parse a Gerber file and store it in the gerbv_project_t struct, and
	   then immediately parse a second copy */
	mainProject->open_layer_from_filename("example3-input.gbx");
	mainProject->open_layer_from_filename("example3-input.gbx");

	/* make sure we parsed the files */
	if ((mainProject->file.size() < 2) || (mainProject->file[0] == nullptr)
			|| (mainProject->file[1] == nullptr)) {
		std::println(stderr, "There was an error parsing the files.");
		gerbv_destroy_project(mainProject);
		return 1;
	}
	
	/* translate the second image (file[1]) up and right by 0.02 inches */
	mainProject->file[1]->transform.translateY = 0.02;
	mainProject->file[1]->transform.translateX = 0.02;
	
	/* change the color of the first image (file[0]) to green */
	gerbv_color_t greenishColor = {10000, 65000, 10000};
	mainProject->file[0]->color = greenishColor;
	
	/* export a rendered PNG image of the project, using the autoscale version
	   to automatically center the image */
	mainProject->export_png_autoscaled(640, 480, "example3-output.png");
	
	/* destroy the project, which will in turn destroy all child images */
	gerbv_destroy_project(mainProject);
	return 0;
}