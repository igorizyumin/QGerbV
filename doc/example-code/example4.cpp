/*------------------------------------------------------------------------------
	Filename: example4.cpp
	
	Description: Loads example4-input.gbx, searches through the file and
		removes any entities with a width less than 60mils, and re-exports
		the modified image to a new RS274X file.

	Instructions: Make sure you are in the example-code directory, and compile
		this program with the following command:

	c++ -Wall -g `pkg-config --cflags libgerbv` `pkg-config --libs libgerbv` example4.cpp -o example4

	Run with the following command:
	
	./example4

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

#include <cstddef>
#include <print>

int
main() {
	/* parse and create the image */
	std::unique_ptr<gerbv_image_t> workingImage =
		gerbv_create_rs274x_image_from_filename("example4-input.gbx");
	
	/* make sure we parsed the file */
	if (workingImage == nullptr) {
		std::println(stderr, "There was an error parsing the file.");
		return 1;
	}
		
	/* run through all the nets in the layer */
	for (size_t i = 0; i < workingImage->netlist.size(); i++) {
		const gerbv_net_t &currentNet = workingImage->netlist[i];

		/* check if the net aperture is a circle and has diameter < 0.060 inches */
		if ((currentNet.aperture_state != GERBV_APERTURE_STATE_OFF) &&
				(currentNet.aperture >= 0 && currentNet.aperture < APERTURE_MAX) &&
				(workingImage->aperture[currentNet.aperture] != nullptr) &&
				(workingImage->aperture[currentNet.aperture]->type == GERBV_APTYPE_CIRCLE) &&
				(workingImage->aperture[currentNet.aperture]->parameter[0] < 0.060)) {
			/* we found a path which meets the criteria, so delete the net for
			   demonstration purposes */
			gerbv_net_mark_deleted(workingImage->netlist, i);
		}
	}

	/* export the modified image to a new rs274x file */
	const gerbv_user_transformation_t identityTransform = {0, 0, 1, 1, 0, false, false, false};
	gerbv_export_rs274x_file_from_image("example4-output.gbx", *workingImage, identityTransform);

	return 0;
}